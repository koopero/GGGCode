#pragma once
#include "./Config.h"
#if GGGGX_ENABLE

#include <vector>
#include "./Types.h"
#include "./Command.h"
#include "./Machine.h"
#include "./Matrix.h"
#include "./Operators.h"
#include "./Sample.h"
#include "./gen/CommandConvention.h"
#include "./gen/GXRuntimeEnums.h"

//
// MatrixBlit (G40): copy from a SOURCE register into a DESTINATION register
// through a spatial transform, by INVERSE mapping (iterate dest cells, map each
// to a source coordinate, sample, combine). Faithful port of ts/ggggx/Blit.ts +
// the ts/ggggx/MatrixBlit.ts command. Sampling is delegated to Sample.h.
//
// The transform is affine, selected by `mode`, which says how the flat M
// coefficients fill the internal rank x (rank+1) matrix, which takes a dest cell
// to a source PIXEL. It multiplies before it divides, so a position that is a
// whole pixel comes out as one: going through 0..1 and back lands just below it,
// and the sampler's floor then takes the cell before. The rank
// is the destination's spatial rank ( dim.size() - dimension ). Modes (M reused
// per mode): box (default) = a source min,max rectangle in pixel coords stretched
// to fill the dest (omitted -> full source [0,dim] = identity copy); affine = the
// general matrix; map = (srcAxis,min,max) triples positional by dest axis (dest
// axis k samples source axis srcAxis over [min,max]) -- swaps axes for transpose /
// rotation, and generalizes box; offset = direct per-axis source lookup offsets
// in pixel coordinates. Box subsumes the old scale+translate; a bare box is the
// identity.
//

namespace ggg {

  // Resolve numeric enum values through the generated protocol repository. The
  // same descriptors drive D1/D5, so execution and self-description cannot drift.
  template <typename N>
  inline String blitOptionByIndex( EnumGroupIndex group, N n ) {
    const char *value = ggggxRuntimeEnumName( group, toInteger<Int>( n ) );
    return value ? value : "";
  }

  // The same for a filter or an edge, where an index that names nothing is the
  // first choice, as in TS.
  template <typename N>
  inline String samplingOptionByIndex( EnumGroupIndex group, N n ) {
    const String value = blitOptionByIndex( group, n );
    return value.empty() ? blitOptionByIndex( group, 0 ) : value;
  }

  template <typename N>
  struct BlitTransformT {
    int rank = 0;
    std::vector<N> rows;        // rank rows x (rank+1): a factor per dest axis, then the translation
    std::vector<Index> scale;   // per source axis: what turns the row's result into pixels
    N &at( int r, int c ) { return rows[ (size_t) r * ( rank + 1 ) + c ]; }
    const N &at( int r, int c ) const { return rows[ (size_t) r * ( rank + 1 ) + c ]; }
  };

  // The transform from mode + M coeffs. `srcDims` (source spatial dims) turns
  // `affine`, which speaks of 0..1 on both sides, into pixels, and gives `box`
  // its omitted bounds: the full source extent.
  template <typename N>
  inline BlitTransformT<N> blitBuildTransform( const String &mode, const std::vector<N> &M, int rank,
      const std::vector<Index> &srcDims ) {
    BlitTransformT<N> H;
    H.rank = rank;
    H.rows.assign( (size_t) rank * ( rank + 1 ), N( 0 ) );
    H.scale.assign( (size_t) rank, 1 );
    std::vector<Index> dims( (size_t) rank, 1 );
    for ( int i = 0; i < rank; i++ )
      if ( i < (int) srcDims.size() && srcDims[i] > 0 ) dims[i] = srcDims[i];

    if ( mode == "affine" ) {
      // M = rank rows x (rank+1) cols (linear part + translation), row-major.
      for ( int r = 0; r < rank; r++ )
        for ( int c = 0; c < rank + 1; c++ ) {
          size_t idx = (size_t)( r * ( rank + 1 ) + c );
          H.at( r, c ) = idx < M.size() ? M[idx] : N( r == c ? 1 : 0 );
        }
      H.scale = dims;
      return H;
    }

    if ( mode == "map" ) {
      // M = [ srcAxis, min, max, srcAxis, min, max, ... ], positional by DEST axis:
      // triple k says destination axis k samples SOURCE axis srcAxis over [min,max].
      // Re-pointing a dest axis at a different source axis SWAPS axes -> transpose /
      // rotation; generalizes box. Unspecified dest axes stay identity.
      int triples = (int) M.size() / 3;
      for ( int i = 0; i < rank; i++ ) {
        int a = ( i < triples ) ? (int) refIndex( NumberOps<N>::floor( M[ 3 * i ] ) ) : -1;   // NaN is no axis
        if ( a >= 0 && a < rank ) {
          N lo = M[ 3 * i + 1 ];
          N hi = M[ 3 * i + 2 ];
          H.at( a, i )    = hi - lo;        // dest axis i drives source axis a
          H.at( a, rank ) = lo;
        } else {
          H.at( i, i ) = N( dims[i] );      // unspecified / invalid -> identity
        }
      }
      return H;
    }

    // box: M = [ min_0, max_0, min_1, max_1, ... ] in source PIXEL coords.
    // Omitted min/max default to [0, dim] (full source) => identity copy, and so
    // is an unknown mode.
    const size_t given = mode == "box" ? M.size() : 0;
    for ( int i = 0; i < rank; i++ ) {
      N lo = ( (size_t) 2 * i     < given ) ? M[ 2 * i ]     : N( 0 );
      N hi = ( (size_t) 2 * i + 1 < given ) ? M[ 2 * i + 1 ] : N( dims[i] );
      H.at( i, i )    = hi - lo;
      H.at( i, rank ) = lo;
    }
    return H;
  }

  // The source position, in pixels, of a destination cell.
  template <typename N>
  inline std::vector<N> blitApplyTransform( const BlitTransformT<N> &H, const std::vector<Index> &cell,
      const std::vector<Index> &destDims ) {
    std::vector<N> out( (size_t) H.rank );
    std::vector<RatioTerm<N>> terms( (size_t) H.rank + 1 );
    for ( int r = 0; r < H.rank; r++ ) {
      terms[0] = { H.at( r, H.rank ), H.scale[r], 1 };
      for ( int k = 0; k < H.rank; k++ )
        terms[ (size_t) k + 1 ] = { H.at( r, k ), (std::int64_t) H.scale[r] * cell[k], destDims[k] };
      out[r] = NumberOps<N>::sumRatios( terms );
    }
    return out;
  }

  template <class T = DefaultTraits>
  struct BlitOptionsT {
    using Number = typename T::Number;
    using Coordinate = typename T::Coordinate;
    int dimension = 0;
    String mode = "box";
    std::vector<Coordinate> matrix;
    std::vector<Index> offset;
    std::vector<Index> size;
    OperatorId op = OperatorId::Set;
    std::vector<String> filter;      // F: per-axis filter (continue-last)
    std::vector<String> edges;       // E: per-axis edge (continue-last)
  };
  using BlitOptions = BlitOptionsT<>;

  // Footprint (source texels, per spatial axis) covered by one dest texel: how
  // far a step of one dest texel moves in the source, max over the dest axes.
  template <typename N>
  inline std::vector<N> blitFootprint( const BlitTransformT<N> &H, const std::vector<Index> &destDims ) {
    std::vector<N> fp( (size_t) H.rank, N( 0 ) );
    for ( int r = 0; r < H.rank; r++ )
      for ( int k = 0; k < H.rank; k++ ) {
        const N d = NumberOps<N>::abs( NumberOps<N>::sumRatios( { { H.at( r, k ), H.scale[r], destDims[k] } } ) );
        if ( d > fp[r] ) fp[r] = d;
      }
    return fp;
  }

  // Inverse-mapping driver; the destination is mutated in place. Returns false,
  // so the command can report OZ, when the blit cannot run (destination is the
  // source, unknown combine operator, dimension out of range) or the operator
  // could not combine a cell.
  template <class T>
  inline bool Blit( MatrixBaseT<T> *dest, MatrixBaseT<T> *source, const BlitOptionsT<T> &o,
      WorkMeter *meter = nullptr ) {
    using Number = typename T::Number;
    using Coordinate = typename T::Coordinate;
    // Cells are written as the source is sampled, so a blit onto itself would
    // read its own output. Refused whole, as in G41, even where the region read
    // and the region written are apart.
    if ( dest == source ) return false;
    if ( o.op == OperatorId::Unknown ) return false;

    int dimension = o.dimension;
    // D counts the leading channel axes, so it has to fit inside the dest's own
    // dim list: a negative count would size the channel prefix with a huge
    // (size_t) length (std::length_error -> abort), and past the end there are
    // no spatial axes left to transform. Fail instead (OZ).
    if ( dimension < 0 || dimension > (int) dest->dim.size() ) return false;
    // A buffer made with no size has no cells to copy, as in TS.
    if ( !source->sizeScalar() || !dest->sizeScalar() ) return true;
    int rank = (int) dest->dim.size() - dimension;

    std::vector<Index> destSpatial;
    for ( int a = 0; a < rank; a++ )
      destSpatial.push_back( dest->dim[ dimension + a ] );

    std::vector<Index> srcSpatial;
    for ( int a = 0; a < rank; a++ )
      srcSpatial.push_back( ( dimension + a < (int) source->dim.size() ) ? source->dim[ dimension + a ] : 1 );

    const bool offsetOnly = o.mode == "offset";
    BlitTransformT<Coordinate> H;
    if ( !offsetOnly ) H = blitBuildTransform( o.mode, o.matrix, rank, srcSpatial );
    // The footprint drives magnify vs minify, and is the same for every cell.
    const std::vector<Coordinate> fp = offsetOnly
      ? std::vector<Coordinate>( (size_t) rank, Coordinate( 1 ) ) : blitFootprint( H, destSpatial );

    std::vector<Index> offset, size;
    if ( !ClipBox( destSpatial, o.offset, o.size, offset, size ) ) return true;

    bool ok = true;
    std::vector<Index> cell( (size_t) rank, 0 );

    // Odometer over the dest region; runs once for rank 0 (a single cell).
    bool more = true;
    while ( more ) {
      std::vector<Index> destCell( (size_t) rank );
      for ( int a = 0; a < rank; a++ ) destCell[a] = cell[a] + offset[a];

      std::vector<Coordinate> src;
      if ( offsetOnly )
        for ( int a = 0; a < rank; a++ )
          src.push_back( Coordinate( destCell[a] )
            + ( a < (int) o.matrix.size() ? o.matrix[a] : Coordinate( 0 ) ) );
      else src = blitApplyTransform( H, destCell, destSpatial );

      std::vector<Coordinate> pos( (size_t) dimension, Coordinate( 0 ) );
      pos.insert( pos.end(), src.begin(), src.end() );

      // Sample per-axis: filter (I) interpolates the point; a fold (F) reduces the
      // footprint when minifying.
      std::vector<Number> sampled = Sample(
        source, pos, dimension, o.filter, o.edges, fp, true, meter
      );
      if ( !spendWork( meter ) ) return true;

      std::vector<Coordinate> destPos( (size_t) dimension, Coordinate( 0 ) );
      destPos.insert( destPos.end(), destCell.begin(), destCell.end() );
      for ( int ch = 0; ch < (int) sampled.size(); ch++ ) {
        if ( dimension > 0 ) destPos[0] = ch;   // single leading channel axis
        Index off = sampleOffset( dest->dim, destPos );
        if ( off < 0 ) continue;
        Number current = dest->readScalarFloat( off, 0 );
        Number result;
        if ( applyOperator( o.op, current, sampled[ch], result ) )
          dest->writeScalarFloat( result, off );
        else
          ok = false;
      }

      // advance the odometer
      more = false;
      for ( int i = 0; i < rank; i++ ) {
        if ( ++cell[i] < size[i] ) { more = true; break; }
        cell[i] = 0;
      }
    }

    return ok;
  }

  // G40 -- blit between registers. Args: R source, W dest, M coeffs, T mode,
  // P/S region, D channel dim, Q operator, F per-axis filter (linear/nearest point
  // or mean/min/max/add footprint fold), E per-axis edge.
  template <class T = DefaultTraits>
  class MatrixBlitT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;

    MatrixBaseT<T> *source = nullptr;
    MatrixBaseT<T> *dest = nullptr;
    BlitOptionsT<T> opt;
  public:
    MatrixBlitT() {
      name = "G40";
      this->keeps = 2 * ( sizeof( String ) + sizeof( typename T::Number ) );
      describe( "Blit (transform-copy) between registers." );
      addArg( Register, "source register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Target, "destination register index or name; must differ from the source", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Transform, "transform coeffs (per mode): box = source min,max pairs; map = (srcAxis,min,max) triples per dest axis; affine = matrix; offset = source pixel offsets", "comma-list:number;one-or-more", ArgumentKind::Number );
      addArg( Storage, "transform mode: box (default) / affine / map / offset", "",
        ArgumentKind::Enum, (Int) EnumGroupIndex::Transform );
      addArg( Offset, "dest region offset", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Size, "dest region size", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Dimension, "channel dimension count", "", ArgumentKind::Number );
      addArg( Operator, "combine operator into dest cell", "", ArgumentKind::Enum,
        (Int) EnumGroupIndex::Operator );
      addArg( Failure, "per-axis filter (list): 0 linear / 1 nearest / 2 mean / 3 min / 4 max / 5 add", "comma-list:enum;continue-last",
        ArgumentKind::Enum, (Int) EnumGroupIndex::Filter );
      addArg( Encoding, "per-axis edge (list): 0 loop / 1 hold / 2 mirror / 3 zero", "comma-list:enum;continue-last",
        ArgumentKind::Enum, (Int) EnumGroupIndex::Edge );
    }

    void hookDone() override { opt = BlitOptionsT<T>(); }
    void hookCommand() override {
      source = nullptr; dest = nullptr; opt = BlitOptionsT<T>(); okay = 1;
    }

    void hookNumber() override {
      switch ( code ) {
        case Register:  source = machine->getRegister( refIndex( number ) ); break;
        case Target:    dest = machine->getRegister( refIndex( number ) ); break;
        case Transform: opt.matrix.push_back( number ); break;
        case Storage:   opt.mode = blitOptionByIndex( EnumGroupIndex::Transform, number );
                        if ( opt.mode.empty() ) opt.mode = "box";
                        break;
        case Offset:    opt.offset.push_back( argIndex( number ) ); break;
        case Size:      opt.size.push_back( argIndex( number ) ); break;
        case Dimension: opt.dimension = argIndex( number ); break;
        case Operator:  opt.op = operatorIdByIndex( (Int) refIndex( number ) ); break;
        case Failure:   opt.filter.push_back( samplingOptionByIndex( EnumGroupIndex::Filter, number ) ); break;
        case Encoding:  opt.edges.push_back( samplingOptionByIndex( EnumGroupIndex::Edge, number ) ); break;
        default: break;
      }
    }

    void hookString() override {
      switch ( code ) {
        case Register: source = machine->resolveRegisterByName( string ); break;
        case Target:    dest = machine->resolveRegisterByName( string ); break;
        case Storage:   opt.mode = string; break;
        case Operator:  opt.op = operatorIdByName( string ); break;
        case Failure:   opt.filter.push_back( string ); break;
        case Encoding:  opt.edges.push_back( string ); break;
        default: break;
      }
    }

    void hookFinish() override {
      if ( !source || !dest ) { machine->outputFail( (Int) GGGFail::BufferNotFound ); return; }
      bool ok = Blit( dest, source, opt, &machine->meter );
      if ( ok ) machine->outputOK();
      else machine->outputFail( (Int) GGGFail::BlitFailed );
    }
  };
  using MatrixBlit = MatrixBlitT<>;

}; // namespace ggg
#endif
