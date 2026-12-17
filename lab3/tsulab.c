#include <linux/errno.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/timekeeping.h>

static struct proc_dir_entry *tsu_entry;

static int show_uptime(struct seq_file *output, void *unused)
{
	seq_printf(output, "Uptime: %lld seconds\n",
		   (long long)ktime_get_boottime_seconds());
	return 0;
}

static int __init tsu_uptime_init(void)
{
	tsu_entry = proc_create_single("tsulab", 0444, NULL, show_uptime);
	if (!tsu_entry)
		return -ENOMEM;

	pr_info("Welcome to the Tomsk State University\n");
	return 0;
}

static void __exit tsu_uptime_exit(void)
{
	proc_remove(tsu_entry);
	pr_info("Tomsk State University forever!\n");
}

module_init(tsu_uptime_init);
module_exit(tsu_uptime_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Reports Linux system uptime through /proc/tsulab");
