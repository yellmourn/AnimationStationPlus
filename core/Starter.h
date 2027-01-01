#pragma once

#include "Model.h"

// Our own artwork to start with: a mouth with all shapes for speaking, and a whole character that is ready to walk, blink and turn.
namespace Asp::Starter {
Part mouth(const QString& name);                                // its middle is at (0, 0), about 120 wide
QList<DrawingPtr> mouths(const QPointF& middle, double scale);
// Front to back, attached and named, `height` tall in the picture with its feet at `feet`. Adds its boards and helpers too.
QString addBackground(Project* p, bool locked);             // a meadow with seven layers that pass at different speeds; StarterScene.cpp
QString addCharacter(Project* p, const QPointF& feet, double height);
// Two children in a park with a house, a tree and a balloon: drawn with outlines and flat colors, to try the styles on.
void addPark(Project* p);
} // namespace Asp::Starter
