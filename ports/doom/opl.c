#include "opl3.h"
#include "opl.h"
#include "opl_queue.h"

#define RATE 48000

static opl3_chip chip;
static opl_callback_queue_t *queue;
static uint64_t now, offset;
static int paused;

void opl_mix(int *mix, int n)
{
	static short buffer[1024][2];
	while (queue && n) {
		opl_callback_t callback;
		void *data;
		int part = n > 1024 ? 1024 : n;
		if (!paused && !OPL_Queue_IsEmpty(queue)) {
			uint64_t next = OPL_Queue_Peek(queue) + offset;
			uint64_t until = next > now ? ((next - now) * RATE + OPL_SECOND - 1) / OPL_SECOND : 0;
			if (until < (uint64_t)part)
				part = until;
		}
		OPL3_GenerateStream(&chip, buffer[0], part);
		for (int i = 0; i < part; i++, mix += 2) {
			mix[0] += buffer[i][0];
			mix[1] += buffer[i][1];
		}
		n -= part;
		uint64_t us = (uint64_t)part * OPL_SECOND / RATE;
		now += us;
		if (paused)
			offset += us;
		while (!OPL_Queue_IsEmpty(queue) && now >= OPL_Queue_Peek(queue) + offset &&
		       OPL_Queue_Pop(queue, &callback, &data))
			callback(data);
	}
}

opl_init_result_t OPL_Init(unsigned int port)
{
	(void)port;
	queue = OPL_Queue_Create();
	OPL3_Reset(&chip, RATE);
	now = offset = paused = 0;
	return OPL_INIT_OPL3;
}

void OPL_Shutdown(void)
{
	OPL_Queue_Destroy(queue);
	queue = 0;
}

void OPL_SetSampleRate(unsigned int rate)
{
	(void)rate;
}

void OPL_WriteRegister(int reg, int value)
{
	OPL3_WriteRegBuffered(&chip, reg, value);
}

void OPL_InitRegisters(int opl3)
{
	for (int bank = 0; bank <= (opl3 ? 0x100 : 0); bank += 0x100) {
		if (bank)
			OPL_WriteRegister(OPL_REG_NEW, 1);
		for (int r = OPL_REGS_LEVEL; r <= OPL_REGS_LEVEL + OPL_NUM_OPERATORS; r++)
			OPL_WriteRegister(r | bank, 0x3f);
		for (int r = OPL_REGS_ATTACK; r <= OPL_REGS_WAVEFORM + OPL_NUM_OPERATORS; r++)
			OPL_WriteRegister(r | bank, 0);
		for (int r = 1; r < OPL_REGS_LEVEL; r++)
			OPL_WriteRegister(r | bank, 0);
		if (!bank)
			OPL_WriteRegister(OPL_REG_WAVEFORM_ENABLE, 0x20);
	}
	OPL_WriteRegister(OPL_REG_FM_MODE, 0x40);
	if (opl3)
		OPL_WriteRegister(OPL_REG_NEW, 1);
}

void OPL_SetCallback(uint64_t us, opl_callback_t callback, void *data)
{
	OPL_Queue_Push(queue, callback, data, now - offset + us);
}

void OPL_ClearCallbacks(void)
{
	OPL_Queue_Clear(queue);
}

void OPL_AdjustCallbacks(float factor)
{
	OPL_Queue_AdjustCallbacks(queue, now, factor);
}

void OPL_SetPaused(int on)
{
	paused = on;
}

void OPL_Lock(void)
{
}

void OPL_Unlock(void)
{
}
