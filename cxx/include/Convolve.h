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
// MatrixConvolve (G41): slide a KERNEL register over a SOURCE register and write
// one reduced value per DESTINATION cell. Faithful port of ts/ggggx/Convolve.ts +
// the ts/ggggx/MatrixConvolve.ts command; taps are read through Sample.h
// (nearest, pixel coordinates), so the edge rules are the sampler's own.
//
// The kernel's dims are its size per spatial axis; axes past its rank count as
// size 1. Correlation: the source cell for tap t is dest + t - anchor, no flip.
// Modes: add (default) / normalized / min / max. Every mode uses w * v per tap
// and skips zero weights. On a zero-edge axis an outside tap takes no part. A
// cell where no tap took part (or normalized taps of zero total weight) gets 0.
//
// Sums are kept in ConvolveAccumulator<Number>: the Number itself for IEEE
// types, and the wide raw integer for fixed-point ScaledNumbers, so partial sums
// do not saturate on the way to a result that fits (clamped once at the end).
//

namespace ggg {

  // Accumulation in the number's own type (IEEE float / double).
  template <typename N>
  struct ConvolveAccumulator {
    using Acc = N;
    static Acc of( N value ) { return value; }
    static Acc product( N weight, N value ) { return weight * value; }
    static N result( Acc acc ) { return acc; }
    static N ratio( Acc acc, Acc weight ) { return acc / weight; }
  };

  // Fixed point: accumulate raw values (Scale == 1.0) in Wide, round each
  // product back to Scale once, and clamp to Rep only when writing the result.
  template <typename Rep, std::int64_t Scale, typename Wide, bool FloatInterop>
  struct ConvolveAccumulator<ScaledNumber<Rep, Scale, Wide, FloatInterop>> {
    using N = ScaledNumber<Rep, Scale, Wide, FloatInterop>;
    using Acc = Wide;
    static Acc of( N value ) { return static_cast<Wide>( value.raw() ); }
    static Acc product( N weight, N value ) {
      const Wide p = static_cast<Wide>( weight.raw() ) * static_cast<Wide>( value.raw() );
      const Wide half = static_cast<Wide>( Scale ) / 2;
      return p < 0 ? ( p - half ) / static_cast<Wide>( Scale )
                   : ( p + half ) / static_cast<Wide>( Scale );
    }
    static N result( Acc acc ) { return N::fromRaw( acc ); }
    static N ratio( Acc acc, Acc weight ) { return N::fromRatio( acc, weight ); }
  };

  namespace ConvolveOpt {
    constexpr const char *Add        = "add";
    constexpr const char *Normalized = "normalized";
    constexpr const char *Min        = "min";
    constexpr const char *Max        = "max";
  }

  inline bool convolveModeKnown( const String &mode ) {
    return mode == ConvolveOpt::Add || mode == ConvolveOpt::Normalized
      || mode == ConvolveOpt::Min || mode == ConvolveOpt::Max;
  }

  struct ConvolveOptions {
    int dimension = 0;
    String mode = ConvolveOpt::Add;
    std::vector<Index> anchor;       // V: kernel cell over each dest cell
    std::vector<Index> offset;       // P: dest region offset
    std::vector<Index> size;         // S: dest region size
    OperatorId op = OperatorId::Set; // Q
    std::vector<String> edges;       // E: per-axis edge (continue-last)
  };

  // Kernel size per destination spatial axis (missing kernel axes = 1).
  inline std::vector<Index> convolveKernelDims( const DimType &kernelDim, int rank ) {
    std::vector<Index> kdim( (size_t) rank, 1 );
    for ( int a = 0; a < rank && a < (int) kernelDim.size(); a++ )
      kdim[a] = kernelDim[a] > 0 ? kernelDim[a] : 1;
    return kdim;
  }

  // Whether the convolve can run. Checked before any write, so a refused command
  // leaves the destination untouched. Mirrors convolveProblem in Convolve.ts.
  template <class T>
  inline bool convolveCanRun( MatrixBaseT<T> *dest, MatrixBaseT<T> *source,
      MatrixBaseT<T> *kernel, const ConvolveOptions &o ) {
    using Acc = typename ConvolveAccumulator<typename T::Number>::Acc;
    using Accumulator = ConvolveAccumulator<typename T::Number>;
    if ( dest == source || dest == kernel ) return false;
    if ( dest->holdsText() || source->holdsText() || kernel->holdsText() ) return false;
    if ( o.op == OperatorId::Unknown ) return false;
    if ( !convolveModeKnown( o.mode ) ) return false;
    // D counts the leading channel axes: a negative count or one past the end of
    // the dest's dim list leaves a negative spatial rank (which would size the
    // channel prefix with a huge size_t length -- length_error, abort).
    if ( o.dimension < 0 || o.dimension > (int) dest->dim.size() ) return false;
    int rank = (int) dest->dim.size() - o.dimension;
    for ( int a = rank; a < (int) kernel->dim.size(); a++ )
      if ( kernel->dim[a] > 1 ) return false;
    if ( o.mode == ConvolveOpt::Normalized ) {
      Index count = 1;
      for ( Index d : kernel->dim ) count *= d > 0 ? d : 1;
      Acc total = Acc( 0 );
      for ( Index i = 0; i < count; i++ )
        total += Accumulator::of( kernel->readScalarFloat( i, 0 ) );
      if ( total == Acc( 0 ) ) return false;
    }
    return true;
  }

  template <class T>
  inline void Convolve( MatrixBaseT<T> *dest, MatrixBaseT<T> *source,
      MatrixBaseT<T> *kernel, const ConvolveOptions &o, WorkMeter *meter = nullptr ) {
    using Number = typename T::Number;
    using Coordinate = typename T::Coordinate;
    using Accumulator = ConvolveAccumulator<Number>;
    using Acc = typename Accumulator::Acc;

    const int dimension = o.dimension;
    // Out-of-range channel dims are a no-op, not a crash: the command layer
    // refuses them via convolveCanRun; a direct caller gets nothing rather
    // than a negative rank and huge size_t vectors.
    if ( dimension < 0 || dimension > (int) dest->dim.size() ) return;
    int rank = (int) dest->dim.size() - dimension;
    const bool isMin = o.mode == ConvolveOpt::Min;
    const bool isMax = o.mode == ConvolveOpt::Max;
    const bool normalized = o.mode == ConvolveOpt::Normalized;

    std::vector<Index> destSpatial, srcSpatial;
    std::vector<bool> zeroEdge;
    static const String dfltEdge = SampleOpt::Repeat;
    for ( int a = 0; a < rank; a++ ) {
      destSpatial.push_back( dest->dim[ dimension + a ] );
      srcSpatial.push_back( ( dimension + a < (int) source->dim.size() ) ? source->dim[ dimension + a ] : 1 );
      zeroEdge.push_back( samplePick( o.edges, a, dfltEdge ) == SampleOpt::Zero );
    }

    Index channels = 1;
    for ( int d = 0; d < dimension && d < (int) dest->dim.size(); d++ ) channels *= dest->dim[d];
    if ( channels < 1 ) channels = 1;

    // Read the kernel once: the taps with a non-zero weight, as offsets from
    // the anchor. Kernel axis 0 is the innermost (stride-1) axis.
    const std::vector<Index> kdim = convolveKernelDims( kernel->dim, rank );
    std::vector<Index> anchor( (size_t) rank );
    for ( int a = 0; a < rank; a++ )
      anchor[a] = a < (int) o.anchor.size() ? o.anchor[a] : kdim[a] / 2;

    if ( !spendWork( meter, kernel->sizeScalar() ) ) return;
    struct Tap { Number w; std::vector<Index> shift; };
    std::vector<Tap> taps;
    {
      std::vector<Index> tap( (size_t) rank, 0 );
      bool more = true;
      while ( more ) {
        Index flat = 0, stride = 1;
        for ( int a = 0; a < rank; a++ ) { flat += tap[a] * stride; stride *= kdim[a]; }
        Number w = kernel->readScalarFloat( flat, 0 );
        if ( w != Number( 0 ) ) {
          Tap t; t.w = w; t.shift.resize( (size_t) rank );
          for ( int a = 0; a < rank; a++ ) t.shift[a] = tap[a] - anchor[a];
          taps.push_back( t );
        }
        more = false;
        for ( int a = 0; a < rank; a++ ) {
          if ( ++tap[a] < kdim[a] ) { more = true; break; }
          tap[a] = 0;
        }
      }
    }

    std::vector<Index> offset, size;
    if ( !ClipBox( destSpatial, o.offset, o.size, offset, size ) ) return;
    static const std::vector<String> nearest = { SampleOpt::Nearest };
    std::vector<Index> cell( (size_t) rank, 0 );
    std::vector<Acc> acc( (size_t) channels );

    // Odometer over the dest region; runs once for rank 0 (a single cell).
    bool more = true;
    while ( more ) {
      if ( !spendWork( meter, channels ) ) return;
      std::vector<Index> destCoord( (size_t) rank );
      for ( int a = 0; a < rank; a++ )
        destCoord[a] = cell[a] + offset[a];

      bool took = false;
      Acc weight = Acc( 0 );
      for ( const Tap &tap : taps ) {
        if ( !spendWork( meter, channels ) ) return;
        std::vector<Coordinate> pos( (size_t) dimension, Coordinate( 0 ) );
        bool absent = false;
        for ( int a = 0; a < rank; a++ ) {
          Index s = destCoord[a] + tap.shift[a];
          if ( zeroEdge[a] && ( s < 0 || s >= srcSpatial[a] ) ) { absent = true; break; }
          pos.push_back( Coordinate( s ) );
        }
        if ( absent ) continue;

        std::vector<Number> sampled = Sample(
          source, pos, dimension, nearest, o.edges, {}, true
        );
        weight += Accumulator::of( tap.w );
        for ( Index i = 0; i < channels; i++ ) {
          Number v = i < (Index) sampled.size() ? sampled[i] : Number( 0 );
          Acc p = Accumulator::product( tap.w, v );
          if ( !took ) acc[i] = p;
          else if ( isMin ) acc[i] = p < acc[i] || p != p ? p : acc[i];
          else if ( isMax ) acc[i] = p > acc[i] || p != p ? p : acc[i];
          else acc[i] += p;
        }
        took = true;
      }

      std::vector<Coordinate> destPos( (size_t) dimension, Coordinate( 0 ) );
      for ( int a = 0; a < rank; a++ ) destPos.push_back( Coordinate( destCoord[a] ) );
      for ( Index ch = 0; ch < channels; ch++ ) {
        Number out = Number( 0 );
        if ( took ) {
          if ( normalized ) out = weight == Acc( 0 ) ? Number( 0 ) : Accumulator::ratio( acc[ch], weight );
          else out = Accumulator::result( acc[ch] );
        }
        if ( dimension > 0 ) destPos[0] = Coordinate( ch );   // single leading channel axis, as Blit
        Index off = sampleOffset( dest->dim, destPos );
        if ( off < 0 ) continue;
        Number current = dest->readScalarFloat( off, 0 );
        Number result;
        if ( applyOperator( o.op, current, out, result ) )
          dest->writeScalarFloat( result, off );
      }

      more = false;
      for ( int i = 0; i < rank; i++ ) {
        if ( ++cell[i] < size[i] ) { more = true; break; }
        cell[i] = 0;
      }
    }
  }

  // G41 -- convolve a register with a kernel register. Args: R source, W dest,
  // M kernel, T mode, V anchor, P/S region, D channel dim, Q operator, E edge.
  template <class T = DefaultTraits>
  class MatrixConvolveT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;

    using Number = typename T::Number;
    MatrixBaseT<T> *source = nullptr;
    MatrixBaseT<T> *dest = nullptr;
    MatrixBaseT<T> *kernel = nullptr;
    ConvolveOptions opt;
  public:
    MatrixConvolveT() {
      name = "G41";
      this->keeps = 2 * ( sizeof( String ) + sizeof( typename T::Number ) );
      describe( "Convolve (correlate) a register with a kernel register." );
      addArg( Register, "source register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Target, "destination register index or name; must differ from the source and kernel", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::MatrixRegister );
      addArg( Transform, "kernel register index or name; its dims are the kernel size per spatial axis", "",
        ArgumentKind::Reference, (Int) EnumGroupIndex::MatrixRegister );
      addArg( Storage, "mode: add (default) / normalized / min / max", "",
        ArgumentKind::Enum, (Int) EnumGroupIndex::ConvolveMode );
      addArg( Value, "kernel anchor per axis (default floor(size/2))", "comma-list:number;one-or-more",
        ArgumentKind::Number );
      addArg( Offset, "dest region offset", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Size, "dest region size", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Dimension, "channel dimension count", "", ArgumentKind::Number );
      addArg( Operator, "combine operator into dest cell", "", ArgumentKind::Enum,
        (Int) EnumGroupIndex::Operator );
      addArg( Encoding, "per-axis edge (list): 0 loop / 1 hold / 2 mirror / 3 zero (outside taps take no part)",
        "comma-list:enum;continue-last", ArgumentKind::Enum, (Int) EnumGroupIndex::Edge );
    }

    void hookDone() override { opt = ConvolveOptions(); }
    void hookCommand() override {
      source = nullptr; dest = nullptr; kernel = nullptr; opt = ConvolveOptions(); okay = 1;
    }

    void hookNumber() override {
      switch ( code ) {
        case Register:  source = machine->getRegister( refIndex( number ) ); break;
        case Target:    dest = machine->getRegister( refIndex( number ) ); break;
        case Transform: kernel = machine->getRegister( refIndex( number ) ); break;
        case Storage:   opt.mode = blitOptionByIndex( EnumGroupIndex::ConvolveMode, number ); break;
        case Value:     opt.anchor.push_back( argIndex( number ) ); break;
        case Offset:    opt.offset.push_back( argIndex( number ) ); break;
        case Size:      opt.size.push_back( argIndex( number ) ); break;
        case Dimension: opt.dimension = argIndex( number ); break;
        case Operator:  opt.op = operatorIdByIndex( (Int) refIndex( number ) ); break;
        case Encoding:  opt.edges.push_back( samplingOptionByIndex( EnumGroupIndex::Edge, number ) ); break;
        default: break;
      }
    }

    void hookString() override {
      switch ( code ) {
        case Register:  source = machine->resolveRegisterByName( string ); break;
        case Target:    dest = machine->resolveRegisterByName( string ); break;
        case Transform: kernel = machine->resolveRegisterByName( string ); break;
        case Storage:   opt.mode = string; break;
        case Operator:  opt.op = operatorIdByName( string ); break;
        case Encoding:  opt.edges.push_back( string ); break;
        default: break;
      }
    }

    void hookFinish() override {
      if ( !source || !dest || !kernel ) { machine->outputFail( (Int) GGGFail::BufferNotFound ); return; }
      if ( !convolveCanRun( dest, source, kernel, opt ) ) {
        machine->outputFail( (Int) GGGFail::BlitFailed );
        return;
      }
      // The kernel is unpacked into a list of taps, each with a shift per axis.
      const size_t tap = 2 * ( sizeof( std::vector<Index> ) + sizeof( Number ) ) + 16
        + dest->dim.size() * sizeof( Index );
      if ( !machine->hold( (size_t) kernel->sizeScalar() * tap ) ) return;
      Convolve( dest, source, kernel, opt, &machine->meter );
      machine->outputOK();
    }
  };
  using MatrixConvolve = MatrixConvolveT<>;

}; // namespace ggg
#endif
