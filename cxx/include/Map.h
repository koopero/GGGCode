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
#include "./Blit.h"
#include "./gen/CommandConvention.h"
#include "./gen/GXRuntimeEnums.h"

//
// MatrixMap (G42): look each SOURCE value up in a TABLE register and write the
// result into the DESTINATION cell at the same coordinate. Faithful port of
// ts/ggggx/Map.ts + the ts/ggggx/MatrixMap.ts command; the table is read
// through Sample.h (pixel coordinates), so filter and edge rules are the
// sampler's own.
//
// The table ends in K lookup axes (T, default 1); axes before them are
// channels. K source values make one position: on axis k a value v reads
// x = (v - lo) / (hi - lo) * (N - 1), one lo,hi pair per axis (continue-last);
// with no domain a value is its own index. Filter (linear default / nearest =
// floor) and edge (hold default) are per lookup axis, continue-last. The
// destination has C channels (first D dims); the source ends in the same
// spatial shape with S channels before it (S == K: one position for every
// channel; S == C*K: channel c reads source channels c*K .. c*K+K-1); the table
// is rank K (shared) or rank D+K with the destination's channel dims (one table
// per channel). A cell's source channels are read before any of its channels
// is written, so the source may be the destination.
//

namespace ggg {

  template <class T>
  struct MapOptionsT {
    int dimension = 0;
    int lookupRank = 1;                      // T: K lookup axes
    std::vector<typename T::Number> domain;  // V: lo,hi pairs per lookup axis
    std::vector<String> filter;      // F: per lookup axis (continue-last)
    std::vector<String> edges;       // E: per lookup axis (continue-last)
    std::vector<Index> offset;       // P: dest region offset
    std::vector<Index> size;         // S: dest region size
    OperatorId op = OperatorId::Set; // Q
  };

  struct MapShape {
    Index channels = 1;           // C
    std::vector<Index> spatial;   // destination spatial dims
    Index sourceChannels = 1;     // S: K or C*K
    bool tableChannels = false;   // one table per destination channel
    std::vector<Index> entries;   // N per lookup axis
  };

  inline Index mapProduct( const DimType &dim, size_t from, size_t to ) {
    Index n = 1;
    for ( size_t d = from; d < to && d < dim.size(); d++ ) n *= dim[d] > 0 ? dim[d] : 1;
    return n;
  }

  // The resolved shapes, or false when they do not fit (see Map.ts shapeOf).
  inline bool mapShape( const DimType &dest, const DimType &source, const DimType &table,
      int dimension, int K, MapShape &out ) {
    if ( K < 1 ) return false;
    if ( dimension < 0 || dimension > (int) dest.size() ) return false;
    out.spatial.assign( dest.begin() + dimension, dest.end() );
    out.channels = mapProduct( dest, 0, (size_t) dimension );

    const int lead = (int) source.size() - (int) out.spatial.size();
    if ( lead < 0 ) return false;
    for ( size_t a = 0; a < out.spatial.size(); a++ )
      if ( source[ (size_t) lead + a ] != out.spatial[a] ) return false;
    out.sourceChannels = mapProduct( source, 0, (size_t) lead );
    if ( out.sourceChannels != K && out.sourceChannels != out.channels * K ) return false;

    if ( (int) table.size() == K ) out.tableChannels = false;
    else if ( (int) table.size() == dimension + K ) {
      for ( int d = 0; d < dimension; d++ ) if ( table[d] != dest[d] ) return false;
      out.tableChannels = true;
    } else return false;

    out.entries.clear();
    for ( size_t a = table.size() - (size_t) K; a < table.size(); a++ )
      out.entries.push_back( table[a] > 0 ? table[a] : 1 );
    return true;
  }

  // Filter list, with an out-of-range F index ("" here) as index 0 (linear), as
  // TS resolves it; empty means linear on every axis.
  template <class T>
  inline std::vector<String> mapFilters( const MapOptionsT<T> &o ) {
    if ( o.filter.empty() ) return { SampleOpt::Linear };
    std::vector<String> out;
    for ( const String &f : o.filter ) out.push_back( f.empty() ? String( SampleOpt::Linear ) : f );
    return out;
  }

  // Edge list: empty means hold on every axis; an out-of-range E index is
  // index 0 (loop).
  template <class T>
  inline std::vector<String> mapEdges( const MapOptionsT<T> &o ) {
    if ( o.edges.empty() ) return { SampleOpt::Hold };
    std::vector<String> out;
    for ( const String &e : o.edges ) out.push_back( e.empty() ? String( SampleOpt::Repeat ) : e );
    return out;
  }

  // Whether the map can run. Checked before any write, so a refused command
  // leaves the destination untouched. Mirrors mapProblem in Map.ts.
  template <class T>
  inline bool mapCanRun( MatrixBaseT<T> *dest, MatrixBaseT<T> *source,
      MatrixBaseT<T> *table, const MapOptionsT<T> &o ) {
    if ( dest == table ) return false;
    if ( dest->holdsText() || source->holdsText() || table->holdsText() ) return false;
    if ( o.op == OperatorId::Unknown ) return false;
    MapShape shape;
    if ( !mapShape( dest->dim, source->dim, table->dim, o.dimension, o.lookupRank, shape ) ) return false;
    for ( const String &f : mapFilters( o ) )
      if ( f != SampleOpt::Linear && f != SampleOpt::Nearest ) return false;
    if ( !o.domain.empty() ) {
      if ( o.domain.size() % 2 ) return false;
      const int pairs = (int) o.domain.size() / 2;
      if ( pairs > o.lookupRank ) return false;
      for ( int k = 0; k < o.lookupRank; k++ ) {
        const size_t p = (size_t) ( k < pairs ? k : pairs - 1 );
        if ( o.domain[ 2 * p ] == o.domain[ 2 * p + 1 ] && shape.entries[ (size_t) k ] > 1 ) return false;
      }
    }
    return true;
  }

  template <class T>
  inline void MapTable( MatrixBaseT<T> *dest, MatrixBaseT<T> *source,
      MatrixBaseT<T> *table, const MapOptionsT<T> &o, WorkMeter *meter = nullptr ) {
    using Number = typename T::Number;
    using Coordinate = typename T::Coordinate;

    MapShape shape;
    if ( !mapShape( dest->dim, source->dim, table->dim, o.dimension, o.lookupRank, shape ) ) return;
    const int dimension = o.dimension;
    const int rank = (int) shape.spatial.size();
    const int K = o.lookupRank;
    const Index C = shape.channels, S = shape.sourceChannels;

    const std::vector<String> filter = mapFilters( o );
    const std::vector<String> edges = mapEdges( o );
    const Index tableDimension = shape.tableChannels ? dimension : 0;
    const int pairs = (int) o.domain.size() / 2;
    const bool hasDomain = pairs > 0 && o.domain.size() % 2 == 0;

    // The table values at the position made of values[from .. from+K-1].
    auto lookup = [&]( const std::vector<Number> &values, Index from ) {
      std::vector<Coordinate> pos( (size_t) tableDimension, Coordinate( 0 ) );
      for ( int k = 0; k < K; k++ ) {
        Coordinate x = Coordinate( values[ (size_t) ( from + k ) ] );
        if ( hasDomain ) {
          const size_t p = (size_t) ( k < pairs ? k : pairs - 1 );
          const Coordinate lo = Coordinate( o.domain[ 2 * p ] ), hi = Coordinate( o.domain[ 2 * p + 1 ] );
          // Divide before multiplying: the ratio stays near [0,1], so a large
          // table cannot overflow a fixed-point coordinate on the way.
          x = lo == hi ? Coordinate( 0 )
            : ( x - lo ) / ( hi - lo ) * Coordinate( shape.entries[ (size_t) k ] - 1 );
        }
        pos.push_back( x );
      }
      return Sample( table, pos, tableDimension, filter, edges, {}, true, meter );
    };

    // Region: P/S over the destination's spatial axes, clipped to it.
    std::vector<Index> offset, size;
    if ( !ClipBox( shape.spatial, o.offset, o.size, offset, size ) ) return;

    const size_t sourceLead = source->dim.size() - (size_t) rank;
    std::vector<Number> inputs( (size_t) S ), result( (size_t) C );
    std::vector<Index> cell( (size_t) rank, 0 );

    // Odometer over the dest region; runs once for rank 0 (a single cell).
    bool more = true;
    while ( more ) {
      if ( !spendWork( meter, S + C ) ) return;
      std::vector<Coordinate> sourcePos( sourceLead, Coordinate( 0 ) );
      std::vector<Coordinate> destPos( (size_t) dimension, Coordinate( 0 ) );
      for ( int a = 0; a < rank; a++ ) {
        sourcePos.push_back( Coordinate( cell[a] + offset[a] ) );
        destPos.push_back( Coordinate( cell[a] + offset[a] ) );
      }
      const Index sourceBase = sampleOffset( source->dim, sourcePos );
      const Index destBase = sampleOffset( dest->dim, destPos );

      if ( sourceBase >= 0 && destBase >= 0 ) {
        for ( Index s = 0; s < S; s++ ) inputs[s] = source->readScalarFloat( sourceBase + s, 0 );
        if ( S == K ) {
          const std::vector<Number> row = lookup( inputs, 0 );
          for ( Index c = 0; c < C; c++ ) result[c] = row[ shape.tableChannels ? c : 0 ];
        } else {
          for ( Index c = 0; c < C; c++ ) {
            const std::vector<Number> row = lookup( inputs, c * K );
            result[c] = row[ shape.tableChannels ? c : 0 ];
          }
        }
        if ( meter && meter->over() ) return;
        for ( Index c = 0; c < C; c++ ) {
          const Number current = dest->readScalarFloat( destBase + c, 0 );
          Number combined;
          if ( applyOperator( o.op, current, result[c], combined ) )
            dest->writeScalarFloat( combined, destBase + c );
        }
      }

      more = false;
      for ( int i = 0; i < rank; i++ ) {
        if ( ++cell[i] < size[i] ) { more = true; break; }
        cell[i] = 0;
      }
    }
  }

  // G42 -- map a register through a lookup-table register. Args: R source, W
  // dest, M table, T lookup rank, V domain, F filter, E edge, P/S region, D channel dim,
  // Q operator.
  template <class T = DefaultTraits>
  class MatrixMapT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;

    MatrixBaseT<T> *source = nullptr;
    MatrixBaseT<T> *dest = nullptr;
    MatrixBaseT<T> *table = nullptr;
    MapOptionsT<T> opt;
  public:
    MatrixMapT() {
      name = "G42";
      this->keeps = 2 * ( sizeof( String ) + sizeof( typename T::Number ) );
      describe( "Map each source value through a lookup-table register." );
      addArg( Register, "source register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Target, "destination register index or name; may be the source, must differ from the table", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::MatrixRegister );
      addArg( Transform, "table register index or name: D channel axes (or none), then T lookup axes", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::MatrixRegister );
      addArg( Storage, "lookup rank: how many lookup axes the table has (default 1)", "",
        ArgumentKind::Number );
      addArg( Value, "domain lo,hi per lookup axis, continue-last (default 0,N-1)", "comma-list:number;one-or-more",
        ArgumentKind::Number );
      addArg( Failure, "per-lookup-axis filter (list): 0 linear (default) / 1 nearest (the cell at or below)",
        "comma-list:enum;continue-last", ArgumentKind::Enum, (Int) EnumGroupIndex::Filter );
      addArg( Encoding, "per-lookup-axis edge (list): 0 loop / 1 hold (default) / 2 mirror / 3 zero",
        "comma-list:enum;continue-last", ArgumentKind::Enum, (Int) EnumGroupIndex::Edge );
      addArg( Offset, "dest region offset", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Size, "dest region size", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Dimension, "channel dimension count", "", ArgumentKind::Number );
      addArg( Operator, "combine operator into dest cell", "", ArgumentKind::Enum,
        (Int) EnumGroupIndex::Operator );
    }

    void hookDone() override { opt = MapOptionsT<T>(); }
    void hookCommand() override {
      source = nullptr; dest = nullptr; table = nullptr; opt = MapOptionsT<T>(); okay = 1;
    }

    void hookNumber() override {
      switch ( code ) {
        case Register:  source = machine->getRegister( refIndex( number ) ); break;
        case Target:    dest = machine->getRegister( refIndex( number ) ); break;
        case Transform: table = machine->getRegister( refIndex( number ) ); break;
        case Storage:   opt.lookupRank = argIndex( number ); break;
        case Value:     opt.domain.push_back( number ); break;
        case Failure:   opt.filter.push_back( samplingOptionByIndex( EnumGroupIndex::Filter, number ) ); break;
        case Encoding:  opt.edges.push_back( samplingOptionByIndex( EnumGroupIndex::Edge, number ) ); break;
        case Offset:    opt.offset.push_back( argIndex( number ) ); break;
        case Size:      opt.size.push_back( argIndex( number ) ); break;
        case Dimension: opt.dimension = argIndex( number ); break;
        case Operator:  opt.op = operatorIdByIndex( (Int) refIndex( number ) ); break;
        default: break;
      }
    }

    void hookString() override {
      switch ( code ) {
        case Register:  source = machine->resolveRegisterByName( string ); break;
        case Target:    dest = machine->resolveRegisterByName( string ); break;
        case Transform: table = machine->resolveRegisterByName( string ); break;
        case Storage:   opt.lookupRank = 0; break;   // T is a number: refuse a string
        case Failure:   opt.filter.push_back( string ); break;
        case Encoding:  opt.edges.push_back( string ); break;
        case Operator:  opt.op = operatorIdByName( string ); break;
        default: break;
      }
    }

    void hookFinish() override {
      if ( !source || !dest || !table ) { machine->outputFail( (Int) GGGFail::BufferNotFound ); return; }
      if ( !mapCanRun( dest, source, table, opt ) ) {
        machine->outputFail( (Int) GGGFail::BlitFailed );
        return;
      }
      MapTable( dest, source, table, opt, &machine->meter );
      machine->outputOK();
    }
  };
  using MatrixMap = MatrixMapT<>;

}; // namespace ggg
#endif
