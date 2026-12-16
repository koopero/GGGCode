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
// The table's last axis is the lookup axis (N cells); axes before it are
// channels. A value v reads table position x = (v - lo) / (hi - lo) * (N - 1);
// with no domain a value is its own index. Filter: linear (default) / nearest
// (floor). Edge: hold by default. The destination has C channels (first D
// dims); the source ends in the same spatial shape with S channels before it
// (S == 1 indexes every channel, S == C looks channel c up in source channel
// c); the table is rank 1 (shared) or rank D+1 with the destination's channel
// dims (one row per channel). A cell's source channels are read before any of
// its channels is written, so the source may be the destination.
//

namespace ggg {

  template <class T>
  struct MapOptionsT {
    int dimension = 0;
    std::vector<typename T::Number> domain;  // V: lo,hi (one pair: one lookup axis)
    std::vector<String> filter;      // F: first value applies
    std::vector<String> edges;       // E: first value applies
    std::vector<Index> offset;       // P: dest region offset
    std::vector<Index> size;         // S: dest region size
    OperatorId op = OperatorId::Set; // Q
  };

  struct MapShape {
    Index channels = 1;           // C
    std::vector<Index> spatial;   // destination spatial dims
    Index sourceChannels = 1;     // S
    bool tableChannels = false;   // one table row per destination channel
    Index entries = 1;            // N
  };

  inline Index mapProduct( const DimType &dim, size_t from, size_t to ) {
    Index n = 1;
    for ( size_t d = from; d < to && d < dim.size(); d++ ) n *= dim[d] > 0 ? dim[d] : 1;
    return n;
  }

  // The resolved shapes, or false when they do not fit (see Map.ts shapeOf).
  inline bool mapShape( const DimType &dest, const DimType &source, const DimType &table,
      int dimension, MapShape &out ) {
    if ( dimension < 0 || dimension > (int) dest.size() ) return false;
    out.spatial.assign( dest.begin() + dimension, dest.end() );
    out.channels = mapProduct( dest, 0, (size_t) dimension );

    const int lead = (int) source.size() - (int) out.spatial.size();
    if ( lead < 0 ) return false;
    for ( size_t a = 0; a < out.spatial.size(); a++ )
      if ( source[ (size_t) lead + a ] != out.spatial[a] ) return false;
    out.sourceChannels = mapProduct( source, 0, (size_t) lead );
    if ( out.sourceChannels != 1 && out.sourceChannels != out.channels ) return false;

    if ( table.size() == 1 ) out.tableChannels = false;
    else if ( (int) table.size() == dimension + 1 ) {
      for ( int d = 0; d < dimension; d++ ) if ( table[d] != dest[d] ) return false;
      out.tableChannels = true;
    } else return false;

    const Index n = table.empty() ? 1 : table.back();
    out.entries = n > 0 ? n : 1;
    return true;
  }

  template <class T>
  inline const String & mapFilter( const MapOptionsT<T> &o ) {
    static const String linear = SampleOpt::Linear;
    // An out-of-range F index resolves to "" here; TS falls back to index 0.
    return ( o.filter.empty() || o.filter[0].empty() ) ? linear : o.filter[0];
  }

  template <class T>
  inline const String & mapEdge( const MapOptionsT<T> &o ) {
    static const String hold = SampleOpt::Hold;
    static const String repeat = SampleOpt::Repeat;
    if ( o.edges.empty() ) return hold;
    return o.edges[0].empty() ? repeat : o.edges[0];   // out-of-range E index -> index 0
  }

  // Whether the map can run. Checked before any write, so a refused command
  // leaves the destination untouched. Mirrors mapProblem in Map.ts.
  template <class T>
  inline bool mapCanRun( MatrixBaseT<T> *dest, MatrixBaseT<T> *source,
      MatrixBaseT<T> *table, const MapOptionsT<T> &o ) {
    if ( dest == table ) return false;
    if ( o.op == OperatorId::Unknown ) return false;
    MapShape shape;
    if ( !mapShape( dest->dim, source->dim, table->dim, o.dimension, shape ) ) return false;
    const String &filter = mapFilter( o );
    if ( filter != SampleOpt::Linear && filter != SampleOpt::Nearest ) return false;
    if ( !o.domain.empty() ) {
      if ( o.domain.size() != 2 ) return false;
      if ( o.domain[0] == o.domain[1] && shape.entries > 1 ) return false;
    }
    return true;
  }

  template <class T>
  inline void MapTable( MatrixBaseT<T> *dest, MatrixBaseT<T> *source,
      MatrixBaseT<T> *table, const MapOptionsT<T> &o ) {
    using Number = typename T::Number;
    using Coordinate = typename T::Coordinate;

    MapShape shape;
    if ( !mapShape( dest->dim, source->dim, table->dim, o.dimension, shape ) ) return;
    const int dimension = o.dimension;
    const int rank = (int) shape.spatial.size();
    const Index C = shape.channels, S = shape.sourceChannels;

    const std::vector<String> filter = { mapFilter( o ) };
    const std::vector<String> edges = { mapEdge( o ) };
    const Index tableDimension = shape.tableChannels ? dimension : 0;
    const bool hasDomain = o.domain.size() == 2;
    const Coordinate lo = hasDomain ? Coordinate( o.domain[0] ) : Coordinate( 0 );
    const Coordinate hi = hasDomain ? Coordinate( o.domain[1] ) : Coordinate( 0 );
    const Coordinate last = Coordinate( shape.entries - 1 );

    auto lookup = [&]( Number v ) {
      Coordinate x = Coordinate( v );
      if ( hasDomain ) x = lo == hi ? Coordinate( 0 ) : ( x - lo ) / ( hi - lo ) * last;
      std::vector<Coordinate> pos( (size_t) tableDimension, Coordinate( 0 ) );
      pos.push_back( x );
      return Sample( table, pos, tableDimension, filter, edges, {}, true );
    };

    // Region: P/S over the destination's spatial axes, clipped to it.
    std::vector<Index> offset( (size_t) rank ), size( (size_t) rank );
    for ( int a = 0; a < rank; a++ ) {
      const Index d = shape.spatial[a];
      offset[a] = a < (int) o.offset.size() && o.offset[a] > 0 ? o.offset[a] : 0;
      Index s = o.size.empty() ? d : ( a < (int) o.size.size() ? o.size[a] : d );
      if ( s > d - offset[a] ) s = d - offset[a];
      size[a] = s > 0 ? s : 0;
      if ( size[a] == 0 ) return;
    }

    const size_t sourceLead = source->dim.size() - (size_t) rank;
    std::vector<Number> inputs( (size_t) S ), result( (size_t) C );
    std::vector<Index> cell( (size_t) rank, 0 );

    // Odometer over the dest region; runs once for rank 0 (a single cell).
    bool more = true;
    while ( more ) {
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
        if ( S == 1 ) {
          const std::vector<Number> row = lookup( inputs[0] );
          for ( Index c = 0; c < C; c++ ) result[c] = row[ shape.tableChannels ? c : 0 ];
        } else {
          for ( Index c = 0; c < C; c++ ) {
            const std::vector<Number> row = lookup( inputs[c] );
            result[c] = row[ shape.tableChannels ? c : 0 ];
          }
        }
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
  // dest, M table, V domain, F filter, E edge, P/S region, D channel dim,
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
      describe( "Map each source value through a lookup-table register." );
      addArg( Register, "source register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Target, "destination register index or name; may be the source, must differ from the table", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::MatrixRegister );
      addArg( Transform, "table register index or name; its last axis is the lookup axis, axes before it are channels", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::MatrixRegister );
      addArg( Value, "domain lo,hi per lookup axis (default 0,N-1)", "comma-list:number;one-or-more",
        ArgumentKind::Number );
      addArg( Failure, "filter: 0 linear (default) / 1 nearest (the cell at or below)", "",
        ArgumentKind::Enum, (Int) EnumGroupIndex::Filter );
      addArg( Encoding, "edge for values off the table: 0 loop / 1 hold (default) / 2 mirror / 3 zero", "",
        ArgumentKind::Enum, (Int) EnumGroupIndex::Edge );
      addArg( Offset, "dest region offset", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Size, "dest region size", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Dimension, "channel dimension count", "", ArgumentKind::Number );
      addArg( Operator, "combine operator into dest cell", "", ArgumentKind::Enum,
        (Int) EnumGroupIndex::Operator );
    }

    void hookCommand() override {
      source = nullptr; dest = nullptr; table = nullptr; opt = MapOptionsT<T>(); okay = 1;
    }

    void hookNumber() override {
      switch ( code ) {
        case Register:  source = machine->getRegister( (Index) number ); break;
        case Target:    dest = machine->getRegister( (Index) number ); break;
        case Transform: table = machine->getRegister( (Index) number ); break;
        case Value:     opt.domain.push_back( number ); break;
        case Failure:   opt.filter.push_back( blitOptionByIndex( EnumGroupIndex::Filter, number ) ); break;
        case Encoding:  opt.edges.push_back( blitOptionByIndex( EnumGroupIndex::Edge, number ) ); break;
        case Offset:    opt.offset.push_back( (Index) number ); break;
        case Size:      opt.size.push_back( (Index) number ); break;
        case Dimension: opt.dimension = (Index) number; break;
        case Operator:  opt.op = operatorIdByIndex( (Int) number ); break;
        default: break;
      }
    }

    void hookString() override {
      switch ( code ) {
        case Register:  source = machine->resolveRegisterByName( string ); break;
        case Target:    dest = machine->resolveRegisterByName( string ); break;
        case Transform: table = machine->resolveRegisterByName( string ); break;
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
      MapTable( dest, source, table, opt );
      machine->outputOK();
    }
  };
  using MatrixMap = MatrixMapT<>;

}; // namespace ggg
#endif
