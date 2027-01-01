/* No invented mass is ever worded as a number, and the catalog cannot show one
 * that it does not hold. */
#include <assert.h>
#include <math.h>
#include <string.h>
#include "bh_mass_source.h"
#include "blackhole_objects.h"

int main(void)
{
    char s[64];
    bh_mass_note(s, sizeof s, 0, 0);
    assert(!strcmp(s, "mass not measured"));
    bh_mass_note(s, sizeof s, 6.9, 8.2);
    assert(!strcmp(s, "mass 6.9 to 8.2 suns"));
    bh_mass_note(s, sizeof s, 0, 7.3);
    assert(!strcmp(s, "mass under 7.3 suns"));
    bh_mass_note(s, sizeof s, 8, 0);
    assert(!strcmp(s, "mass over 8 suns"));
    bh_mass_note(s, sizeof s, 1.41e9, 2.07e9);
    assert(!strcmp(s, "mass 1.41bn to 2.07bn suns"));
    assert(fabs(bh_mass_nominal(1e2, 1e6) - 1e4) < 1e-6);
    assert(bh_mass_largest(0, 36, 29) == 0);
    assert(bh_mass_largest(1, 36, 0) == 0);
    assert(bh_mass_largest(1, 29, 36) == 36);
    return 0;
}
