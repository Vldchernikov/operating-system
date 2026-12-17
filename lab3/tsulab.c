#include <linux/version.h>
#include <linux/jiffies.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>

#define LAB_PROC_FILE "tsulab"

static struct proc_dir_entry *tsu_proc_entry;

static int tsulab_show(struct seq_file *output, void *unused)
{
	seq_printf(output, "Uptime: %lu seconds\n",
		   (jiffies - INITIAL_JIFFIES) / HZ);
	return 0;
}

static int tsulab_open(struct inode *inode, struct file *file)
{
	return single_open(file, tsulab_show, NULL);
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 6, 0)
static const struct proc_ops tsulab_fops = {
	.proc_open = tsulab_open,
	.proc_read = seq_read,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};
#else
static const struct file_operations tsulab_fops = {
	.open = tsulab_open,
	.read = seq_read,
	.llseek = seq_lseek,
	.release = single_release,
};
#endif

static int __init tsu_lab_init(void)
{
	tsu_proc_entry = proc_create(LAB_PROC_FILE, 0644, NULL, &tsulab_fops);
	if (!tsu_proc_entry) {
		pr_err("tsulab: proc_create failed for /proc/%s\n", LAB_PROC_FILE);
		return -ENOMEM;
	}

	pr_info("Welcome to the Tomsk State University\n");
	return 0;
}

static void __exit tsu_lab_exit(void)
{
	proc_remove(tsu_proc_entry);
	pr_info("Tomsk State University forever!\n");
}

module_init(tsu_lab_init);
module_exit(tsu_lab_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("TSU lab: uptime reporting module for /proc/tsulab");
