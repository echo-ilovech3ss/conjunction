#include "glass_protocol.h"
#include <cstdio>
#include <cstdlib>

using namespace Conjunction;

static void check(bool passed, const char *what)
{
    if (!passed) {
        std::fprintf(stderr, "Glass state failed: %s\n", what);
        std::exit(EXIT_FAILURE);
    }
}

int main()
{
    GlassState pending, cached;
    QList<GlassRegionSpec> displayed;
    GlassRegionSpec card;
    card.localRect = QRectF(764, 38, 166, 164);
    pending.regions.emplace().append(card);
    pending.mergeInto(&cached);
    pending.mergeInto(&cached); // input region commit without new glass
    check(cached.consume(displayed), "first frame");
    check(!cached.consume(displayed), "a reused state must preserve the previous frame");
    check(displayed.size() == 1 && displayed.front().localRect == card.localRect, "retained card");

    pending.regions.emplace().append(card);
    pending.mergeInto(&cached);
    card.localRect.translate(140, 0);
    pending.regions.emplace().append(card);
    pending.mergeInto(&cached);
    check(cached.consume(displayed) && displayed.size() == 1, "coalesced frames");
    check(displayed.front().localRect.x() == 904, "newest position wins");

    pending.regions.emplace();
    pending.mergeInto(&cached);
    check(cached.consume(displayed) && displayed.isEmpty(), "explicit reset clears previous card");
    return 0;
}
