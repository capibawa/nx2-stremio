/* libOpenSLES.so.1: players that would fall back to it are told there is no
 * engine. libsles_standalone ends the whole program when it finds no card. */
#include <stdint.h>
#include <stdio.h>

#define SL_RESULT_FEATURE_UNSUPPORTED 12

typedef const struct { uint8_t uuid[16]; } *interface_id;
static const struct { uint8_t uuid[16]; } ids[4] = {{{1}}, {{2}}, {{3}}, {{4}}};
const interface_id SL_IID_ANDROIDCONFIGURATION = (interface_id)&ids[0];
const interface_id SL_IID_BUFFERQUEUE = (interface_id)&ids[1];
const interface_id SL_IID_ENGINE = (interface_id)&ids[2];
const interface_id SL_IID_PLAY = (interface_id)&ids[3];

uint32_t slCreateEngine(void **engine, uint32_t options, const void *option, uint32_t interfaces, const interface_id *id, const uint32_t *required)
{
	fprintf(stderr, "slCreateEngine: OpenSL ES is not there, only AudioTrack\n");
	*engine = NULL;
	return SL_RESULT_FEATURE_UNSUPPORTED;
}
