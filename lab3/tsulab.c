#include <linux/version.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/fs.h>
#include <linux/timekeeping.h>
#include <linux/slab.h>
#include <linux/uaccess.h>

#define LAB_PROC_FILE "tsulab"

static struct proc_dir_entry *tsu_proc_entry;

struct uptime_text {
	char line[64];
	size_t length;
};

static int tsulab_open(struct inode *inode, struct file *file)
{
	struct uptime_text *text = kmalloc(sizeof(*text), GFP_KERNEL);

	if (!text)
		return -ENOMEM;

	text->length = scnprintf(text->line, sizeof(text->line),
				 "Uptime: %llu seconds\n",
				 (unsigned long long)ktime_get_boottime_seconds());
	file->private_data = text;
	return 0;
}

static ssize_t tsulab_read(struct file *file, char __user *buffer,
			   size_t count, loff_t *offset)
{
	const struct uptime_text *text = file->private_data;
	size_t copied;

	if (*offset < 0)
		return -EINVAL;
	if (*offset >= text->length || !count)
		return 0;

	count = min(count, text->length - (size_t)*offset);
	copied = count - copy_to_user(buffer, text->line + *offset, count);
	if (!copied)
		return -EFAULT;

	*offset += copied;
	return copied;
}

static int tsulab_release(struct inode *inode, struct file *file)
{
	kfree(file->private_data);
	return 0;
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 6, 0)
static const struct proc_ops tsulab_fops = {
	.proc_open = tsulab_open,
	.proc_read = tsulab_read,
	.proc_lseek = default_llseek,
	.proc_release = tsulab_release,
};
#else
static const struct file_operations tsulab_fops = {
	.open = tsulab_open,
	.read = tsulab_read,
	.llseek = default_llseek,
	.release = tsulab_release,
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
