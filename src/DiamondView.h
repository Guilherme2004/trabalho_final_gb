#ifndef DiamondView_h
#define DiamondView_h

#include "TilemapView.h"

// col = matrix column (j), row = matrix row (i), y-down screen coordinates.
// computeDrawPosition returns offset from origin; caller adds origin to get screen pos.
class DiamondView : public TilemapView
{
public:
    void computeDrawPosition(const int col, const int row, const float tw, const float th, float &targetx, float &targety) const
    {
        targetx = (col - row) * tw / 2;
        targety = (col + row) * th / 2;
    }

    // Not used in this application; required by the abstract base class.
    void computeMouseMap(int &col, int &row, const float tw, const float th, const float mx, const float my) const {}

    void computeTileWalking(int &col, int &row, const int direction) const
    {
        switch (direction)
        {
        case DIRECTION_NORTH:     col--; row--; break; // KP8: top of diamond
        case DIRECTION_SOUTH:     col++; row++; break; // KP2: bottom
        case DIRECTION_EAST:      col++; row--; break; // KP6: right
        case DIRECTION_WEST:      col--; row++; break; // KP4: left
        case DIRECTION_NORTHEAST:        row--; break; // KP9
        case DIRECTION_SOUTHWEST:        row++; break; // KP1
        case DIRECTION_NORTHWEST: col--;        break; // KP7
        case DIRECTION_SOUTHEAST: col++;        break; // KP3
        }
    }
};

#endif
