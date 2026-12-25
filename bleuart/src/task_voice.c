#include "task_voice.h"
#include "app_audio_pcm.h"
#include "app_voice_ctrl.h"
#include "blecomm.h"

void task_voice_process_once(void)
{
	voice_ctrl_process_pending();
	Audio_Pcm_CheckAndProcess();
	bleVoiceTxPoll();
}
