#include "gpu/runner.h"

namespace homefire::gpu {
namespace {

Choice& usual() {
  static Choice choice = Choice::automatic;
  return choice;
}

}  // namespace

Choice usual_choice() { return usual(); }
void set_usual_choice(Choice choice) { usual() = choice; }

}  // namespace homefire::gpu
