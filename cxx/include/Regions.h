#pragma once
#include <vector>
#include "./Types.h"
#include "./Dim.h"

namespace ggg {

  // Flat [start, end) runs of a matrix's scalars, end exclusive. Mirrors
  // ts/ggggx/Regions.ts: G10 reads and G25 watches a box given by P/S as a
  // list of such runs, and G25 keeps the runs written since its last poll.
  struct Region {
    Index start;
    Index end;
  };
  typedef std::vector<Region> Regions;

  // Insert `add` into a sorted list of disjoint regions, merging every region
  // it overlaps or touches.
  // The most regions kept for one buffer. As in ts/ggggx/Regions.ts.
  constexpr size_t MaxRegions = 1024;

  inline void RegionsAdd( Regions &list, Region add ) {
    if ( add.start >= add.end ) return;
    // Fast path: a run of writes extending the last region.
    if ( !list.empty() && list.back().end >= add.start && list.back().start <= add.start ) {
      if ( add.end > list.back().end ) list.back().end = add.end;
      return;
    }
    Regions out;
    out.reserve( list.size() + 1 );
    bool placed = false;
    for ( const Region &region : list ) {
      if ( region.end < add.start ) {
        out.push_back( region );
      } else if ( region.start > add.end ) {
        if ( !placed ) { out.push_back( add ); placed = true; }
        out.push_back( region );
      } else {
        if ( region.start < add.start ) add.start = region.start;
        if ( region.end > add.end ) add.end = region.end;
      }
    }
    if ( !placed ) out.push_back( add );
    // Scattered writes could make one region per two cells. Past the limit the
    // whole span counts as changed: a watch may report more than it needs to,
    // never less.
    if ( out.size() > MaxRegions ) out = Regions{ Region{ out.front().start, out.back().end } };
    list.swap( out );
  }

  // The flat runs covering a box, in buffer order. `offset` and `size` are
  // component-first per-axis lists (P and S): a missing offset axis is 0, a
  // missing size axis runs to the end of that axis. The box is clipped to the
  // buffer, so an offset past an axis's end gives no runs. Rows along axis 0
  // are runs; runs that touch are merged.
  inline Regions BoxRegions( const DimType &dim, const std::vector<Index> &offset,
                             const std::vector<Index> &size ) {
    Regions out;
    const Index rank = (Index) dim.size();
    if ( !rank ) return out;
    std::vector<Index> lo( rank ), hi( rank ), strides( rank );
    Index stride = 1;
    for ( Index axis = 0; axis < rank; axis++ ) {
      const Index extent = dim[axis] > 0 ? dim[axis] : 1;
      Index start = axis < (Index) offset.size() ? offset[axis] : 0;
      if ( start < 0 ) start = 0;
      Index end = extent;
      if ( axis < (Index) size.size() ) {
        const Index want = size[axis] > 0 ? size[axis] : 0;
        if ( start + want < end ) end = start + want;
      }
      if ( start >= end ) return Regions();
      lo[axis] = start;
      hi[axis] = end;
      strides[axis] = stride;
      stride *= extent;
    }

    std::vector<Index> coord( lo );
    const Index rowLength = hi[0] - lo[0];
    while ( true ) {
      Index flat = 0;
      for ( Index axis = 0; axis < rank; axis++ ) flat += coord[axis] * strides[axis];
      if ( !out.empty() && out.back().end == flat ) out.back().end = flat + rowLength;
      else out.push_back( Region{ flat, flat + rowLength } );

      Index axis = 1;
      for ( ; axis < rank; axis++ ) {
        coord[axis]++;
        if ( coord[axis] < hi[axis] ) break;
        coord[axis] = lo[axis];
      }
      if ( axis >= rank ) break;
    }
    return out;
  }

  // A command's P/S region over `dim`, clipped to it: `lo` is the first cell and
  // `extent` the size per axis. As in BoxRegions, an axis P leaves out starts at
  // 0 and one S leaves out runs to its end. False when no cell is left.
  inline bool ClipBox( const std::vector<Index> &dim, const std::vector<Index> &offset,
                       const std::vector<Index> &size, std::vector<Index> &lo, std::vector<Index> &extent ) {
    lo.assign( dim.size(), 0 );
    extent.assign( dim.size(), 0 );
    for ( size_t a = 0; a < dim.size(); a++ ) {
      const Index d = dim[a] > 0 ? dim[a] : 1;
      if ( a < offset.size() && offset[a] > 0 ) lo[a] = offset[a];
      extent[a] = d - lo[a];
      if ( a < size.size() && size[a] < extent[a] ) extent[a] = size[a];
      if ( extent[a] <= 0 ) return false;
    }
    return true;
  }

  // Append the parts of `list` inside `window` to `out`.
  inline void RegionsClip( const Regions &list, Region window, Regions &out ) {
    for ( const Region &region : list ) {
      const Index s = region.start > window.start ? region.start : window.start;
      const Index e = region.end < window.end ? region.end : window.end;
      if ( s < e ) out.push_back( Region{ s, e } );
    }
  }

  // The parts of `list` outside `window`.
  inline Regions RegionsSubtract( const Regions &list, Region window ) {
    Regions out;
    for ( const Region &region : list ) {
      if ( region.end <= window.start || region.start >= window.end ) {
        out.push_back( region );
        continue;
      }
      if ( region.start < window.start ) out.push_back( Region{ region.start, window.start } );
      if ( region.end > window.end ) out.push_back( Region{ window.end, region.end } );
    }
    return out;
  }

  // G20 reads P as a component-first coordinate and fills the box from there
  // to the end of every axis, wrapping each axis back to its own P. So a flat
  // run replays as one G20 only while it stays inside that box. This gives the
  // end of the piece starting at `pos` (mirrors ReplayPieces in
  // ts/ggggx/MatrixRead.ts).
  inline Index ReplayPieceEnd( const DimType &dim, Index pos, Index end ) {
    Index total = DimSize( dim );
    Index rest = pos;
    Index stride = 1;
    Index span = total;
    for ( Index axis = 0; axis < (Index) dim.size(); axis++ ) {
      const Index size = dim[axis] > 0 ? dim[axis] : 1;
      if ( rest % size ) {
        span = stride * size;
        break;
      }
      rest /= size;
      stride *= size;
    }
    if ( span <= 0 ) return end;
    const Index boundary = ( pos / span + 1 ) * span;
    return boundary < end ? boundary : end;
  }

  // The coordinate G20 needs to start writing at flat offset `pos`, without
  // its trailing zero axes (mirrors ReplayCoord in ts/ggggx/MatrixRead.ts).
  inline DimType ReplayCoord( const DimType &dim, Index pos ) {
    DimType coord;
    const Index rank = (Index) dim.size();
    for ( Index axis = 0; axis < rank; axis++ ) {
      const Index size = dim[axis] > 0 ? dim[axis] : 1;
      coord.push_back( axis == rank - 1 ? pos : pos % size );
      pos /= size;
    }
    while ( coord.size() > 1 && coord.back() == 0 ) coord.pop_back();
    if ( coord.empty() ) coord.push_back( 0 );
    return coord;
  }

}; // namespace ggg
