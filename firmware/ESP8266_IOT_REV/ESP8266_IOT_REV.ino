#include "espnow_water_receiver.h"

void setup() {
  FloodWatchReceiver::begin();
  // put your setup code here, to run once:

}

void loop() {
  FloodWatchReceiver::poll();
  // put your main code here, to run repeatedly:

}
