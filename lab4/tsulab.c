#include <linux/compiler.h>
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/proc_fs.h>
#include <linux/random.h>
#include <linux/seq_file.h>
#include <linux/workqueue.h>

enum {
	MIN_JOBS = 4,
	MAX_JOBS = 6,
	MIN_STAGES = 2,
	MAX_STAGES = 5,
	STAGE_MS = 1000,
	MAX_ACTIVE = 2,
};

struct staged_job {
	struct work_struct work;
	unsigned int id;
	unsigned int stages;
	unsigned int completed;
	bool started;
};

static struct staged_job jobs[MAX_JOBS];
static unsigned int job_count;
static struct workqueue_struct *job_queue;
static struct proc_dir_entry *tsu_entry;
static DEFINE_MUTEX(progress_lock);
static bool stopping;
static const char queue_name[] = "tsulab_queue";

static void run_stages(struct work_struct *work)
{
	struct staged_job *job = container_of(work, struct staged_job, work);
	unsigned int stage;

	for (stage = 1; stage <= job->stages; ++stage) {
		if (READ_ONCE(stopping)) {
			if (stage > 1)
				pr_info("work %u: cancelled after %u/%u stages\n",
					job->id, stage - 1, job->stages);
			return;
		}

		if (stage == 1) {
			mutex_lock(&progress_lock);
			job->started = true;
			mutex_unlock(&progress_lock);
			pr_info("work %u: started, %u stages\n", job->id, job->stages);
		}

		pr_info("work %u: stage %u/%u\n", job->id, stage, job->stages);
		msleep(STAGE_MS);

		mutex_lock(&progress_lock);
		job->completed = stage;
		mutex_unlock(&progress_lock);
	}
	pr_info("work %u: finished\n", job->id);
}

static int show_progress(struct seq_file *output, void *unused)
{
	unsigned int i;

	seq_printf(output, "queue %s: max_active %d, works %u\n",
		   queue_name, MAX_ACTIVE, job_count);
	mutex_lock(&progress_lock);
	for (i = 0; i < job_count; ++i) {
		const struct staged_job *job = &jobs[i];
		unsigned int remaining = job->stages - job->completed;

		if (remaining == 0) {
			seq_printf(output, "work %u: finished, %u/%u stages\n",
				   job->id, job->completed, job->stages);
		} else if (job->started) {
			seq_printf(output, "work %u: running, stage %u/%u, %u s left\n",
				   job->id, job->completed + 1, job->stages, remaining);
		} else {
			seq_printf(output, "work %u: waiting, %u stages, %u s left\n",
				   job->id, job->stages, remaining);
		}
	}
	mutex_unlock(&progress_lock);
	return 0;
}

static int __init tsu_jobs_init(void)
{
	unsigned int i;

	job_queue = alloc_workqueue(queue_name, WQ_UNBOUND, MAX_ACTIVE);
	if (!job_queue)
		return -ENOMEM;

	job_count = MIN_JOBS + get_random_u32_below(MAX_JOBS - MIN_JOBS + 1);
	for (i = 0; i < job_count; ++i) {
		struct staged_job *job = &jobs[i];

		job->id = i + 1;
		job->stages = MIN_STAGES +
			get_random_u32_below(MAX_STAGES - MIN_STAGES + 1);
		INIT_WORK(&job->work, run_stages);
	}

	tsu_entry = proc_create_single("tsulab", 0444, NULL, show_progress);
	if (!tsu_entry) {
		destroy_workqueue(job_queue);
		return -ENOMEM;
	}

	pr_info("Welcome to the Tomsk State University\n");
	pr_info("queue %s: max_active %d, works %u\n", queue_name,
		MAX_ACTIVE, job_count);
	for (i = 0; i < job_count; ++i)
		queue_work(job_queue, &jobs[i].work);
	return 0;
}

static void __exit tsu_jobs_exit(void)
{
	unsigned int finished = 0;
	unsigned int cancelled = 0;
	unsigned int not_started = 0;
	unsigned int i;

	proc_remove(tsu_entry);
	WRITE_ONCE(stopping, true);
	for (i = job_count; i > 0; --i)
		cancel_work_sync(&jobs[i - 1].work);
	destroy_workqueue(job_queue);

	for (i = 0; i < job_count; ++i) {
		const struct staged_job *job = &jobs[i];
		if (job->completed == job->stages) {
			++finished;
			pr_info("work %u: result: finished, %u/%u stages\n", job->id,
				job->completed, job->stages);
		} else if (job->started) {
			++cancelled;
			pr_info("work %u: result: cancelled, %u/%u stages\n", job->id,
				job->completed, job->stages);
		} else {
			++not_started;
			pr_info("work %u: result: cancelled before start\n", job->id);
		}
	}
	pr_info("all works are over: finished %u, cancelled %u, not started %u\n",
		finished, cancelled, not_started);
	pr_info("Tomsk State University forever!\n");
}

module_init(tsu_jobs_init);
module_exit(tsu_jobs_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Runs multistage jobs in a private workqueue");
