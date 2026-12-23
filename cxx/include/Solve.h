#pragma once

#include <cmath>
#include <vector>
#include "./Types.h"
#include "./autogen.h"
#include "./ggg/NumberOps.h"

namespace ggg {
  //
  // Range / multi-axis expansion, ported from the TypeScript reference so the
  // streaming C++ parser produces the same values the TS Machine does.
  //
  //   - buildAxes()        mirrors ParseData.parseExpression (ts/ggg/ParseData.ts)
  //   - resolveAxis()      mirrors Solve.solveRangeAxis        (ts/ggg/Solve.ts)
  //   - CompoundExpansion  streams the register-less paths of Solve.solve /
  //                        Solve.solveRangeAxes, lazily (see below)
  //
  // The parser hands us a flat list of `numbers` plus the `symbols` it saw
  // between them ( : / > < * | ). symbols[i] is the separator that appeared
  // BETWEEN numbers[i] and numbers[i+1], so the symbol *before* numbers[i] is
  // symbols[i-1] (numbers[0] has none). "Blank" -- the reference's isBlank() --
  // is carried by an explicit has* flag per field rather than a NaN sentinel:
  // blankness is a parse fact, not a numeric value, and a fixed-point NumberType
  // has no NaN to spell it with.
  //

  template <class T = DefaultTraits>
  struct RangeAxisT {
    using Number = typename T::Number;

    Number start = 0;
    Number end = 0;
    Number step = 0;
    Number count = 0;
    Number multiplier = 0;
    // Was the field written by the parser? The value is meaningless when false.
    bool hasStart = false;
    bool hasEnd = false;
    bool hasStep = false;
    bool hasCount = false;
    bool hasMultiplier = false;
    bool inclusive = false;
    // True when written with a trailing range symbol and no end ("1:", "1>"): an
    // OPEN range, which runs to the dimension it resolves against. Distinguishes
    // those from a lone axis value, which parses identically otherwise.
    bool open = false;
    // NaN once any slot was written as NaN, even one written over since: such an
    // axis is one NaN, as in TS.
    Number nan = 0;
  };
  using RangeAxis = RangeAxisT<>;

  // The fields of an axis, in the order the reference's Solve expands
  // references written into them (AXIS_SLOTS in ts/ggg/Solve.ts).
  enum AxisField { FieldStart, FieldEnd, FieldStep, FieldCount, FieldMultiplier, AxisFieldCount };

  // T is not deducible from the arguments, so callers name it: buildAxes<T>(...).
  // blanks, when given, marks the numbers written without a value (a symbol with
  // no number before it, ":2" or "0|:2"): the slot still routes, but the field
  // it would have filled stays unwritten and resolves like any omitted one.
  // sources, when given, receives for each AxisField the index into numbers of
  // the value that filled it in the LAST axis (-1 if none did). A subscript uses
  // it to put each reference's values back into the field it was written in.
  template <class T = DefaultTraits>
  inline std::vector<RangeAxisT<T>> buildAxes( const std::vector<typename T::Number> &numbers, const std::vector<Char> &symbols,
                                               const std::vector<bool> *blanks = nullptr, int *sources = nullptr ) {
    std::vector<RangeAxisT<T>> axes;
    RangeAxisT<T> axis;
    int axisIndex = 0;
    int unused[ AxisFieldCount ];
    int *source = sources ? sources : unused;
    for ( int f = 0; f < AxisFieldCount; f++ ) source[f] = -1;
    // A blank end written next to a range symbol (":|1", "0:|2") keeps the axis
    // OPEN on that strength even though no number followed the symbol, with
    // inclusiveness following the symbol -- the TS parser's blankEndSymbol.
    bool blankEnd = false;

    for ( size_t i = 0; i < numbers.size(); i++ ) {
      // symbols normally has one entry between each pair of numbers; values that
      // enter without a preceding separator (a bare unitary/unicode constant
      // before another value) can leave it short, so bound the lookup.
      const Char symbolBefore = ( i >= 1 && i - 1 < symbols.size() ) ? symbols[i-1] : '\0';
      const bool isBlank = blanks && i < blanks->size() && ( *blanks )[i];

      if ( symbolBefore == NextAxis ) {
        if ( blankEnd && !axis.hasEnd ) {
          axis.open = true;   // inclusive was set where the blank end was marked
        }
        axes.push_back( axis );
        axis = RangeAxisT<T>();
        axisIndex = 0;
        blankEnd = false;
        for ( int f = 0; f < AxisFieldCount; f++ ) source[f] = -1;
      }
      const int from = (int) i;
      if ( !isBlank && !( numbers[i] == numbers[i] ) ) axis.nan = numbers[i];

      if ( isBlank ) {
        // A written-but-blank component: the slot exists so the symbol routing
        // stays aligned, but it fills nothing -- the field keeps has* = false
        // and its source stays -1. A blank start just skips the slot; a blank
        // end after ":"/">"/"<" marks the axis open (blank steps and
        // multipliers mark nothing).
        if ( axisIndex == 0 ) {
          axisIndex = 1;
        } else if ( symbolBefore == Range || symbolBefore == Uninclusive || symbolBefore == '<' ) {
          if ( !axis.hasEnd ) {
            blankEnd = true;
            axis.inclusive = symbolBefore == Range;
          }
        }
        continue;
      }

      // The first number of an axis is the start; every later number is routed by
      // the symbol that PRECEDES it, not by position -- so components may be
      // skipped (e.g. "a*m" sets the multiplier with no range, "a/n" a bare count).
      if ( axisIndex == 0 ) {
        axis.start = numbers[i];
        axis.hasStart = true;
        source[FieldStart] = from;
        axisIndex = 1;
      } else if ( symbolBefore == Range || symbolBefore == Uninclusive || symbolBefore == '<' ) {
        // ":"/">"/"<" fill the next empty slot: end -> step -> multiplier (a:b:s:m).
        if ( !axis.hasEnd ) {
          axis.end = numbers[i];
          axis.hasEnd = true;
          axis.inclusive = symbolBefore == Range;
          source[FieldEnd] = from;
        } else if ( !axis.hasStep ) {
          axis.step = numbers[i];
          axis.hasStep = true;
          source[FieldStep] = from;
        } else {
          axis.multiplier = numbers[i];
          axis.hasMultiplier = true;
          source[FieldMultiplier] = from;
        }
      } else if ( symbolBefore == Count ) {
        axis.count = numbers[i];
        axis.hasCount = true;
        source[FieldCount] = from;
      } else if ( symbolBefore == Multiplier ) {
        axis.multiplier = numbers[i];
        axis.hasMultiplier = true;
        source[FieldMultiplier] = from;
      }
    }

    // Trailing range symbol with no end value is an OPEN range ("1:", "1>").
    if ( !numbers.empty() && symbols.size() >= numbers.size() ) {
      const Char trailing = symbols[numbers.size()-1];
      if ( trailing == Range ) {
        axis.open = true;
        axis.inclusive = true;
      } else if ( trailing == Uninclusive || trailing == '<' ) {
        axis.open = true;
        axis.inclusive = false;
      }
    }
    // The last axis keeps its blank-end open mark too (the NextAxis branch
    // above only fires between axes).
    if ( blankEnd && !axis.hasEnd ) {
      axis.open = true;
    }

    axes.push_back( axis );
    return axes;
  }

  // Resolve a single axis into the concrete (first value, step, count) the
  // expansion will walk. This is a faithful port of Solve.solveRangeAxis's
  // start/end/step/count derivation (ts/ggg/Solve.ts); the register-less
  // compound path always passes dimension = stride = 1.
  //
  // solveRangeAxis yields ( start + i*step ) * multiplier. The multiplier is kept
  // apart as `scale`: folded into first and delta, an infinite one gives NaN.
  // `last` is the final value. For a counted range that is the end as written:
  // (n - 1) * (1 / (n - 1)) is a hair under 1 for some n, and further under in
  // fixed point, enough to name the cell before.
  template <class T = DefaultTraits>
  inline void resolveAxis( const RangeAxisT<T> &in, typename T::Number dimension, typename T::Number stride,
                           typename T::Number &first, typename T::Number &delta, typename T::Number &last,
                           typename T::Number &scale, long &count ) {
    using Number = typename T::Number;
    const bool inclusive = in.inclusive;

    // A slot given as NaN makes the axis one NaN, as in TS.
    const Number given[] = { in.hasStart ? in.start : Number( 0 ), in.hasEnd ? in.end : Number( 0 ), in.hasStep ? in.step : Number( 0 ),
                             in.hasCount ? in.count : Number( 0 ), in.hasMultiplier ? in.multiplier : Number( 0 ), in.nan };
    for ( const Number &g : given ) if ( !( g == g ) ) {
      first = last = g;
      delta = 0;
      scale = 1;
      count = 1;
      return;
    }

    Number start = in.hasStart ? in.start : 0;              // start = start || 0

    Number multiplier = in.hasMultiplier ? in.multiplier : stride;

    // A blank end runs to the dimension whether written ":" or ">"; the two
    // differ only in whether the endpoint itself is included. Callers with no
    // dimension pin the end to the start before getting here.
    Number end = in.hasEnd ? in.end : ( inclusive ? dimension - 1 : dimension );

    Number step = in.step;
    bool hasStep = in.hasStep;
    Number c = in.count;
    const bool hasCount = in.hasCount;

    bool endsOnEnd = false;
    // Blank OR zero: a written step of 0 is as unusable as an absent one, which
    // is what the reference's falsy !step test meant.
    if ( !hasStep || step == 0 ) {
      if ( hasCount && c != 0 ) {                              // count (truthy)
        step = ( end - start ) / ( c - ( inclusive ? 1 : 0 ) );
        endsOnEnd = inclusive && c > 1 && c == NumberOps<Number>::floor( c );
      } else {
        step = 1;
      }
      hasStep = true;
    }

    if ( !hasCount ) {
      // step is necessarily present here (the block above always supplies one),
      // so only its truthiness is left to test.
      if ( step != 0 ) {
        c = NumberOps<Number>::floor( ( end - start ) / step );
        if ( inclusive ) c += 1;
      } else {
        c = 1;
      }
    }

    first = start;
    delta = step;
    scale = multiplier;
    // A fractional count rounds up, as in TS. NaN gives no values, and no count
    // is let past what a long holds; the machine's limits stop a long one.
    const long most = 0x3fffffff;
    if ( !( c > 0 ) ) count = 0;
    else if ( c >= Number( (int) most ) ) count = most;
    else {
      count = toInteger<long>( c );
      if ( Number( (int) count ) < c ) count++;
    }
    last = endsOnEnd ? end : count > 1 ? first + Number( (int) ( count - 1 ) ) * delta : first;
  }

  //
  // Lazy, cancellable expansion of a compound (range / multi-axis) value.
  //
  // Replaces the eager solveCompound vector: instead of materializing every
  // value up front (O(values) heap), CompoundExpansion holds only the small
  // per-axis state (O(axes), stack) and streams one value per next() call,
  // mirroring the TS Solve generator. The nested recursion of Solve's
  // solveRangeAxes is reified into an odometer: idx[0] is the fastest-changing
  // (innermost) axis, matching solveAxes' index-0-innermost recursion. Each
  // value is the coordinate-wise sum over axes ( solveAxes' val + offset ).
  //
  // Cancellation: a consumer simply stops calling next() (e.g. `break`s the
  // loop) -- no further values are computed.
  //
  template <class T = DefaultTraits>
  struct CompoundExpansionT {
    using Number = typename T::Number;

    std::vector<Number> first;       // resolved start per axis
    std::vector<Number> delta;       // resolved step per axis
    std::vector<Number> last;        // final value per axis
    std::vector<Number> scale;       // multiplier per axis
    std::vector<long>       count;   // resolved count per axis
    std::vector<long>       idx;     // odometer: current step per axis
    bool done = false;
    // Steps left to the line being solved (Machine.h), if anyone counts them.
    // Skipped coordinates count too: they yield nothing but still take time.
    long *fuel = nullptr;
    // Coordinate mode (dims + strides): first/delta are per-axis COORDINATES,
    // and a combination with any coordinate outside [0, dim) is skipped.
    bool coordinate = false;
    std::vector<Number> dimOf;
    std::vector<Number> strideOf;

    // Register-less expansion: every axis resolves against dimension 1 and stride
    // 1, matching Solve's register-less paths (the print compound).
    // No open dimension in scope: an open axis has nothing to sweep to.
    explicit CompoundExpansionT( const std::vector<RangeAxisT<T>> &axes ) {
      init( axes, nullptr, nullptr, 0, false );
    }

    // openDim is the dimension an OPEN axis ("1:", "1>") sweeps to -- the size of
    // the register a one-axis (flat) subscript was written against.
    CompoundExpansionT( const std::vector<RangeAxisT<T>> &axes, Number openDim ) {
      init( axes, nullptr, nullptr, openDim, true );
    }

    // Coordinate expansion: per-axis dimensions + strides (mirrors
    // Solve.coordinateOffsets). Used by multi-axis subscripts ($x[a|b] and
    // $x@[a|b]): a lone value is that exact coordinate, an open axis sweeps its
    // own dimension, and a coordinate outside its axis is skipped, never spilled
    // into the next row. Each value is the flat offset sum of coord*stride.
    // dims/strides must be sized to axes.
    CompoundExpansionT( const std::vector<RangeAxisT<T>> &axes,
                        const std::vector<Number> &dims,
                        const std::vector<Number> &strides ) {
      coordinate = true;
      dimOf = dims;
      strideOf = strides;
      init( axes, &dims, nullptr, 0, false );
    }

    void init( const std::vector<RangeAxisT<T>> &axes,
               const std::vector<Number> *dims,
               const std::vector<Number> *strides,
               Number openDim, bool hasOpenDim ) {
      const size_t n = axes.size();
      first.resize( n );
      delta.resize( n );
      last.resize( n );
      scale.resize( n );
      count.resize( n );
      idx.assign( n, 0 );
      for ( size_t k = 0; k < n; k++ ) {
        const Number dim    = dims    ? (*dims)[k]    : 1;
        const Number stride = strides ? (*strides)[k] : 1;
        // An OPEN axis sweeps, but only when a dimension is in scope; a lone
        // coordinate value (blank end, no range symbol) is an EXACT single point
        // and pins to start even when one is. Mirrors solveOneAxis/pinBlankEnd
        // (ts/ggg/Solve.ts).
        RangeAxisT<T> axis = axes[k];
        const Number useDim = hasOpenDim ? openDim : dim;
        if ( !axis.hasEnd && !( axis.open && ( hasOpenDim || coordinate ) ) ) {
          axis.end = axis.start;
          // A blank START leaves the end blank too, so resolveAxis still runs it
          // out to the dimension. "$x[:]" -- no numbers at all -- sweeps the
          // whole register on that strength.
          axis.hasEnd = axis.hasStart;
          axis.inclusive = true;
        }
        resolveAxis<T>( axis, useDim, stride, first[k], delta[k], last[k], scale[k], count[k] );
        // Product semantics: any empty axis means the whole expansion is empty
        // (mirrors solveAxes looping zero times at that level).
        if ( count[k] == 0 ) done = true;
      }
      if ( n == 0 ) done = true;
    }

    bool next( Number &out ) {
      while ( !done ) {
        if ( fuel ) {
          *fuel -= *fuel < 0 ? 0 : 1 + (long) ( idx.size() / 8 );
          if ( *fuel < 0 ) { done = true; return false; }
        }
        Number value = 0;
        bool inside = true;
        for ( size_t k = 0; k < idx.size(); k++ ) {
          // Step 0 is the start itself: a count of 1 leaves the step infinite.
          const Number v = ( !idx[k] ? first[k]
            : idx[k] == count[k] - 1 ? last[k] : first[k] + (Number) idx[k] * delta[k] ) * scale[k];
          if ( coordinate ) {
            if ( !( v >= 0 ) || !( v < dimOf[k] ) ) inside = false;
            value += v * strideOf[k];
          } else {
            value += v;
          }
        }
        advance();
        if ( inside ) {
          out = value;
          return true;
        }
      }
      return false;
    }

    // Bump the innermost axis, carrying outward; done once the outermost
    // axis overflows.
    void advance() {
      for ( size_t k = 0; k < idx.size(); k++ ) {
        if ( ++idx[k] < count[k] ) return;
        idx[k] = 0;
      }
      done = true;
    }
  };
  using CompoundExpansion = CompoundExpansionT<>;
}; // namespace ggg
