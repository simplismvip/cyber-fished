#pragma once

void provision_frame(bool entered);
bool provision_handle_short();  // true = consumed (cancel portal); false = main should switch scene
bool provision_handle_long();   // start provisioning