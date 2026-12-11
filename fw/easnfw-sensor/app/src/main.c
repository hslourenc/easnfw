#include "initialization/initialization.h"

/**
 * @brief Report the reset event and confirm the running image.
 *
 * @return 0 on success, or the image confirmation error.
 */
int main(void)
{
	return init_run(INIT_COMPONENT_SENSOR);
}