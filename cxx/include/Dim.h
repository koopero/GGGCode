#pragma once

#include <cstdint>
#include <limits>
#include "./Types.h"

namespace ggg {
  typedef std::vector<Index> DimType;
  
  inline Index DimIndex( const DimType &dim, const DimType &index ) {
    Index i = 0;
    Index j = 1;
    // Like the initializer_list overload: missing trailing coords are 0,
    // extra ones keep the last stride. Never read past either vector.
    for ( Index d = 0; d < (Index) index.size(); d++ ) {
      i += j * index[d];
      if ( d < (Index) dim.size() ) j *= dim[d];
    }
    return i;
  };

  inline Index DimIndex( const DimType &dim, const std::initializer_list<int> &coord ) {
    Index i = 0;
    Index j = 1;
    Index axis = 0;
    for ( int c : coord ) {
      i += j * c;
      if ( axis < (Index) dim.size() ) j *= dim[axis];
      axis++;
    }
    return i;
  };


  inline Index DimIndex( const DimType &dim, const Index &index ) {
    return index;
  };

  inline Index DimSize( const DimType &dim ) {
    // A size too big for an Index stops at its largest value, which no limit
    // lets through, rather than wrapping round to a small one.
    if ( dim.empty() ) return 0;     // no shape, no cells, as in TS
    const std::int64_t most = std::numeric_limits<Index>::max();
    std::int64_t size = 1;
    for ( Index extent : dim ) {
      if ( extent <= 0 ) return 0;
      size *= extent;
      if ( size > most ) size = most;
    }
    return (Index) size;
  };
  // Call copy( fromIndex, toIndex ) for every cell whose coordinate lies
  // inside both shapes (a missing axis is 1), so data survives a reshape by
  // coordinate rather than by flat offset.
  template <typename Copy>
  inline void DimCopyCells( const DimType &from, const DimType &to, Copy copy ) {
    const Index rank = (Index) ( from.size() > to.size() ? from.size() : to.size() );
    Index total = 1;
    for ( Index d = 0; d < (Index) to.size(); d++ ) total *= to[d];
    std::vector<Index> coord( rank, 0 );
    for ( Index toIndex = 0; toIndex < total; toIndex++ ) {
      Index rest = toIndex;
      bool inside = true;
      Index fromIndex = 0, stride = 1;
      for ( Index d = 0; d < rank; d++ ) {
        const Index toExtent = d < (Index) to.size() && to[d] > 0 ? to[d] : 1;
        const Index fromExtent = d < (Index) from.size() && from[d] > 0 ? from[d] : 1;
        coord[d] = rest % toExtent;
        rest /= toExtent;
        if ( coord[d] >= fromExtent ) inside = false;
        fromIndex += coord[d] * stride;
        stride *= fromExtent;
      }
      if ( inside ) copy( fromIndex, toIndex );
    }
  }
}; // namespace ggg