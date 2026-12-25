/* stands in for libapp_util.so: counts what reaches DJI's function */
int g_seen;
int DisplayPortProcess(void *c, void *m, void *u) { (void)c; (void)m; (void)u; return 100 + ++g_seen; }
