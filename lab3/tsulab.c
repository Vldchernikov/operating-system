#include <linux/cpumask.h>
#include <linux/errno.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>

static struct proc_dir_entry *tsu_entry;

static int show_cpu_count(struct seq_file *output, void *unused)
{
	seq_printf(output, "Online logical CPUs: %u\n", num_online_cpus());
	return 0;
}

static int __init tsu_cpu_init(void)
{
	tsu_entry = proc_create_single("tsulab", 0444, NULL, show_cpu_count);
	if (!tsu_entry)
		return -ENOMEM;

	pr_info("Welcome to the Tomsk State University\n");
	return 0;
}

static void __exit tsu_cpu_exit(void)
{
	proc_remove(tsu_entry);
	pr_info("Tomsk State University forever!\n");
}

module_init(tsu_cpu_init);
module_exit(tsu_cpu_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Reports the number of online logical CPUs through /proc/tsulab");
