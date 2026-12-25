enum { CALL_READ=1, CALL_WRITE, CALL_OPEN, CALL_CLOSE, CALL_FORK, CALL_EXEC, CALL_WAIT, CALL_EXIT, CALL_SEEK, CALL_STAT, CALL_POLL, CALL_REMOVE, CALLS };
#define CALL_NAMES "", "read", "write", "open", "close", "fork", "exec", "wait", "exit", "seek", "stat", "poll", "remove"

#define SELF (-12)
#define STORE (-13)
#define CTL(fd) (-256-(fd))
enum { SEEK_CUT=3 };
enum {
	OPEN_NOFOLLOW=1<<8, OPEN_DIRECTORY=1<<9, OPEN_LINK=1<<10, OPEN_TEST=1<<11, OPEN_EFFECTIVE=1<<12,
	OPEN_PEER=1<<13, OPEN_SAME=1<<14, OPEN_AT=1<<15, OPEN_FROM=1<<16
};
