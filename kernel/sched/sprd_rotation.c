// SPDX-License-Identifier: GPL-2.0

#include <linux/syscore_ops.h>

/* ========================= define data struct =========================== */
struct rotation_data {
	struct kthread_worker *worker;
	struct kthread_work work;
	struct task_struct *src_task;
	struct task_struct *dst_task;
	int src_cpu;
	int dst_cpu;
};

#define ENABLE_DELAY_SEC	60
/* A negative value defers to the boot timer until userspace writes. */
static int rotation_enable = -1;
static u64 threshold_time = 40 * NSEC_PER_MSEC;

static struct timer_list rotation_timer;

static DEFINE_PER_CPU(struct rotation_data, rotation_datas);
static DEFINE_RAW_SPINLOCK(rotation_lock);

struct kobject *rotation_global_kobject;

DEFINE_PER_CPU_SHARED_ALIGNED(bool, cpu_reserved);
static ktime_t ktime_last;
static __read_mostly bool sched_ktime_suspended;

static void queue_task_rotation(void)
{
	int i;
	struct rq *dst_rq, *src_rq;
	int src_cpu = nr_cpu_ids, dst_cpu = nr_cpu_ids;
	struct rotation_data *rd = NULL;
	struct task_struct *src = NULL, *dst = NULL;
	u64 now, max_wait = 0, max_run = 0;
	u64 threshold = READ_ONCE(threshold_time);
	cpumask_t big_mask;

	cpumask_clear(&big_mask);
	for_each_cpu_not(i, &min_cap_cpu_mask) {
		if (!cpu_active(i) || is_reserved(i))
			continue;

		/* Prefer normal upmigration if a big CPU has spare capacity. */
		if (!cpu_overutilized(i))
			return;
		cpumask_set_cpu(i, &big_mask);
	}

	if (cpumask_empty(&big_mask))
		return;

	now = sched_ktime_clock();
	for_each_cpu_and(i, &min_cap_cpu_mask, cpu_active_mask) {
		struct task_struct *task;
		u64 start;

		if (is_reserved(i))
			continue;

		task = READ_ONCE(cpu_rq(i)->curr);
		if (READ_ONCE(task->sched_class) != &fair_sched_class ||
		    READ_ONCE(task->state) != TASK_RUNNING ||
		    fits_capacity(task_util_est(task), capacity_of(i)))
			continue;

		start = READ_ONCE(task->last_enqueue_ts);
		if (start < now && now - start > max_wait) {
			max_wait = now - start;
			src_cpu = i;
			src = task;
		}
	}

	if (!src)
		return;

	for_each_cpu(i, &big_mask) {
		struct rq *rq = cpu_rq(i);
		struct task_struct *task = READ_ONCE(rq->curr);
		u64 start;

		if (READ_ONCE(task->sched_class) != &fair_sched_class ||
		    READ_ONCE(rq->nr_running) != 1)
			continue;

		start = READ_ONCE(task->last_enqueue_ts);
		if (start < now && now - start >= threshold &&
		    now - start > max_run) {
			max_run = now - start;
			dst_cpu = i;
			dst = task;
		}
	}

	if (!dst || src_cpu == dst_cpu)
		return;

	src_rq = cpu_rq(src_cpu);
	dst_rq = cpu_rq(dst_cpu);
	double_rq_lock(src_rq, dst_rq);
	/* The lockless scan is only a hint. Recheck before taking refs. */
	if (src_rq->curr == src && dst_rq->curr == dst &&
	    cpu_active(src_cpu) && cpu_active(dst_cpu) &&
	    !src_rq->active_balance && !dst_rq->active_balance &&
	    src->sched_class == &fair_sched_class &&
	    dst->sched_class == &fair_sched_class &&
	    src->state == TASK_RUNNING && dst->state == TASK_RUNNING &&
	    dst_rq->nr_running == 1 && dst->last_enqueue_ts <= now &&
	    now - dst->last_enqueue_ts >= threshold &&
	    !fits_capacity(task_util_est(src), capacity_of(src_cpu)) &&
	    cpumask_test_cpu(dst_cpu, src->cpus_ptr) &&
	    cpumask_test_cpu(src_cpu, dst->cpus_ptr)) {
		get_task_struct(src);
		get_task_struct(dst);
		mark_reserved(src_cpu);
		mark_reserved(dst_cpu);
		rd = &per_cpu(rotation_datas, src_cpu);
		rd->src_task = src;
		rd->dst_task = dst;
		rd->src_cpu = src_cpu;
		rd->dst_cpu = dst_cpu;
	}
	double_rq_unlock(src_rq, dst_rq);

	if (rd) {
		/* The worker may drop both task references immediately. */
		trace_sched_task_rotation(rd->src_cpu, rd->dst_cpu,
					  rd->src_task->pid, rd->dst_task->pid);
		kthread_queue_work(rd->worker, &rd->work);
	}
}

void check_for_task_rotation(void)
{
	static atomic_t ticks = ATOMIC_INIT(0);

	if (READ_ONCE(rotation_enable) != 1 || cpumask_empty(&min_cap_cpu_mask))
		return;

	if (atomic_inc_return(&ticks) <= CONFIG_NR_CPUS / 2)
		return;
	if (!raw_spin_trylock(&rotation_lock))
		return;

	atomic_set(&ticks, 0);
	queue_task_rotation();
	raw_spin_unlock(&rotation_lock);
}

static void do_rotation_task(struct kthread_work *work)
{
	struct rotation_data *rd = container_of(work, struct rotation_data, work);

	migrate_swap(rd->src_task, rd->dst_task, rd->dst_cpu, rd->src_cpu);
	put_task_struct(rd->src_task);
	put_task_struct(rd->dst_task);

	/* Publish both CPUs together to the next rotation scan. */
	raw_spin_lock_irq(&rotation_lock);
	clear_reserved(rd->src_cpu);
	clear_reserved(rd->dst_cpu);
	raw_spin_unlock_irq(&rotation_lock);
}

static void set_rotation_enable(struct timer_list *t)
{
	if (cmpxchg(&rotation_enable, -1, 1) == -1)
		pr_info("start rotation feature\n");
}

/****************sysfs interface***********************/
static ssize_t show_rd_enable(struct kobject *kobj,
		struct kobj_attribute *attr, char *buf)
{
	return sprintf(buf, "%d\n", READ_ONCE(rotation_enable) == 1);
}

static ssize_t store_rd_enable(struct kobject *kobj, struct kobj_attribute *attr,
					const char *buf, size_t count)
{
	int val;
	int ret;

	ret = kstrtoint(buf, 10, &val);
	if (ret || val < 0 || val > 1)
		return -EINVAL;

	WRITE_ONCE(rotation_enable, val);

	return count;
}

static ssize_t show_rd_threshold(struct kobject *kobj,
		struct kobj_attribute *attr, char *buf)
{
	u64 threshold_ms = READ_ONCE(threshold_time);

	do_div(threshold_ms, 1000000);
	return sprintf(buf, "%llums\n", threshold_ms);
}

static ssize_t store_rd_threshold(struct kobject *kobj, struct kobj_attribute *attr,
					const char *buf, size_t count)
{
	unsigned int val;
	int ret;

	ret = kstrtou32(buf, 10, &val);
	if (ret || val <= 16 || val >= 1000)
		return -EINVAL;

	/*value is ms unit*/
	WRITE_ONCE(threshold_time, val * NSEC_PER_MSEC);

	return count;
}

static struct kobj_attribute rd_enable_attr =
	__ATTR(enable, 0644, show_rd_enable, store_rd_enable);

static struct kobj_attribute rd_threshold_attr =
	__ATTR(threshold, 0644, show_rd_threshold, store_rd_threshold);

/* can add more than info. */
static struct attribute *attrs[] = {
	&rd_enable_attr.attr,
	&rd_threshold_attr.attr,
	NULL,
};

static struct attribute_group rotation_attr_group = {
	.attrs = attrs,
};

static int __init rotation_task_init(void)
{
	int ret = 0;
	int i;

	for_each_possible_cpu(i) {
		struct rotation_data *rd = &per_cpu(rotation_datas, i);
		struct sched_param param = { .sched_priority = MAX_RT_PRIO - 1 };
		struct kthread_worker *worker;

		kthread_init_work(&rd->work, do_rotation_task);
		worker = kthread_create_worker(0, "sprd-rotation/%d", i);
		if (IS_ERR(worker)) {
			ret = PTR_ERR(worker);
			goto destroy_workers;
		}

		rd->worker = worker;
		ret = sched_setscheduler_nocheck(worker->task, SCHED_FIFO, &param);
		if (ret)
			goto destroy_workers;
	}

	rotation_global_kobject = kobject_create_and_add("sprd_rotation",
						&cpu_subsys.dev_root->kobj);
	if (!rotation_global_kobject) {
		ret = -ENOMEM;
		goto destroy_workers;
	}

	ret = sysfs_create_group(rotation_global_kobject, &rotation_attr_group);
	if (ret) {
		pr_err("create rotation attribute info fail\n");
		kobject_put(rotation_global_kobject);
		goto destroy_workers;
	}

	timer_setup(&rotation_timer, set_rotation_enable, 0);
	rotation_timer.expires = jiffies + ENABLE_DELAY_SEC * HZ;
	add_timer(&rotation_timer);

	pr_info("%s OK\n", __func__);

	return 0;

destroy_workers:
	for_each_possible_cpu(i) {
		struct rotation_data *rd = &per_cpu(rotation_datas, i);

		if (rd->worker)
			kthread_destroy_worker(rd->worker);
	}
	return ret;
}

late_initcall(rotation_task_init);

u64 sched_ktime_clock(void)
{
	if (unlikely(sched_ktime_suspended))
		return ktime_to_ns(ktime_last);
	return ktime_get_ns();
}

static void sched_resume(void)
{
	sched_ktime_suspended = false;
}

static int sched_suspend(void)
{
	ktime_last = ktime_get();
	sched_ktime_suspended = true;
	return 0;
}

static struct syscore_ops sched_syscore_ops = {
	.resume	= sched_resume,
	.suspend = sched_suspend
};

static int __init sched_init_ops(void)
{
	register_syscore_ops(&sched_syscore_ops);
	return 0;
}
late_initcall(sched_init_ops);
