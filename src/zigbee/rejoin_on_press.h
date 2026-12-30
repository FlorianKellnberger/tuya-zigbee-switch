#ifndef _REJOIN_ON_PRESS_H_
#define _REJOIN_ON_PRESS_H_

/**
 * Call on every action of a user button. If the device is out of reach of its
 * network, it tries to rejoin now instead of waiting for the next regular attempt.
 */
void rejoin_on_press(void);

#endif
