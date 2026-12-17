#pragma once
#include "./Config.h"
#if GGGGX_ENABLE
#include "./Command.h"
#include "./Machine.h"
#include "./Matrix.h"
#include "./Format.h"
#include "./Operators.h"
#include "./gen/CommandConvention.h"
#include "./gen/GXRuntimeEnums.h"
#include "./ggg/NumberOps.h"

namespace ggg {

  // Matrix command layer, mirroring ts/ggggx. Command names are GXCode('G') +
  // CommandConvention number (Write=20, Read=10). Data moves over the wire as
  // replayable writes: a G10 Read response IS a G20 Write the client can apply.
  // Arg codes: R register, P offset, S size/count, V data values, E encoding
  // (G10). The register is resolved from the machine's table.

  // G20 -- write scalar values into a register's matrix starting at offset P.
  template <class T = DefaultTraits>
  class MatrixWriteT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    MatrixBaseT<T> * reg = nullptr;
    Index offset = 0;
    OperatorId op = OperatorId::Set; // Q operator (default set)
  public:
    MatrixWriteT() {
      name = "G20";
      describe( "Write values into a register." );
      addArg( Register, "register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Offset, "start offset", "", ArgumentKind::Number );
      addArg( Operator, "write operator (set/add/mult/...)", "",
        ArgumentKind::Enum, (Int) EnumGroupIndex::Operator );
      addArg( Value, "values to write", "comma-list:number;one-or-more", ArgumentKind::Number );
    }

    void hookCommand() override {
      reg = nullptr; offset = 0; op = OperatorId::Set; okay = 1;
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: reg = machine->getRegister( (Index) number ); break;
        case Offset:   offset = (Index) number; break;
        case Operator:
          op = operatorIdByIndex( (Int) number );
          if ( op == OperatorId::Unknown ) okay = 0;
          break;
        case Value: {                // 'V' -- the values slot
          if ( !reg ) break;
          // Apply the operator: read the current cell, combine with the incoming
          // value, write back (mirrors TS OperatorApply in MatrixWrite).
          Number current = reg->readScalarFloat( offset, 0 );
          Number result;
          if ( applyOperator( op, current, number, result ) ) {
            reg->writeScalarFloat( result, offset );
          } else {
            okay = 0;                // unknown operator -> report failure
          }
          offset++;
          break;
        }
        default: break;
      }
    }

    // R is the universal register selector: numeric -> by index (hookNumber),
    // string -> by name here. L never selects; it only names (G30).
    // Q selects the write operator.
    void hookString() override {
      if ( code == Register )
        reg = machine->resolveRegisterByName( string );
      else if ( code == Operator ) {
        op = operatorIdByName( string );
        if ( op == OperatorId::Unknown ) okay = 0;
      }
    }

    void hookFinish() override {
      if ( !reg ) machine->outputFail( (Int) GGGFail::BufferNotFound );
      else if ( okay ) machine->outputOK();
      else machine->outputFail( (Int) GGGFail::BadOperator );
    }
  };
  using MatrixWrite = MatrixWriteT<>;

  // Hex-list wire encodings (ggggx.encoding): the letter after the 0 prefix,
  // or 0 for decimal. Names come from the generated domain ("V", "0H", "0J",
  // "0G", "0I"); anything else falls back to decimal, as in TS.
  inline Char matrixEncodingLetter( const char *name ) {
    if ( !name || name[0] != '0' || !name[1] || name[2] ) return 0;
    switch ( name[1] ) {
      case HexEncodings::HexNorm2: case HexEncodings::HexNorm1:
      case HexEncodings::HexList2: case HexEncodings::HexList1:
        return name[1];
      default: return 0;
    }
  }

  // One hex-list item, mirroring formatHexListItem in ts/ggg/Format.ts:
  // floor( value * div ) clamped to 0..16^digits-1, lowercase, zero-padded.
  // Bounds are tested before multiplying so Q16.16 never overflows; NaN and
  // values at or below zero give 0.
  template <typename N>
  inline void appendHexListItem( String &out, N value, Char letter ) {
    const bool wide = letter == HexEncodings::HexNorm2 || letter == HexEncodings::HexList2;
    const bool norm = letter == HexEncodings::HexNorm2 || letter == HexEncodings::HexNorm1;
    const long max = wide ? 255 : 15;
    long q;
    if ( !( value > N( 0 ) ) ) q = 0;
    else if ( norm ) q = value >= N( 1 ) ? max : (long) NumberOps<N>::floor( value * N( (int) max ) );
    else q = value >= N( (int) max ) ? max : (long) NumberOps<N>::floor( value );
    if ( q < 0 ) q = 0;
    if ( q > max ) q = max;
    static const char digits[] = "0123456789abcdef";
    if ( wide ) out += digits[ ( q >> 4 ) & 15 ];
    out += digits[ q & 15 ];
  }

  // G10 -- read a region of a register's matrix; respond with a G20 Write the
  // client can replay (R index, P start, V values...).
  template <class T = DefaultTraits>
  class MatrixReadT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    MatrixBaseT<T> * reg = nullptr;
    Index offset = 0;
    Index count = -1;
    Char encoding = 0;               // hex-list letter, 0 = decimal
  public:
    MatrixReadT() {
      name = "G10";
      describe( "Read a region of a register (responds with a G20 write)." );
      addArg( Register, "register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Offset, "start offset", "", ArgumentKind::Number );
      addArg( Size, "scalar count", "", ArgumentKind::Number );
      addArg( Encoding, "wire encoding (index or name)", "", ArgumentKind::Enum,
        (Int) EnumGroupIndex::Encoding );
      this->addResponse( "G20", "Replayable buffer write." );
      this->addResponse( "OK", "Buffer read successfully." );
    }

    void hookCommand() override { reg = nullptr; offset = 0; count = -1; encoding = 0; okay = 1; }

    void hookNumber() override {
      switch ( code ) {
        case Register: reg = machine->getRegister( (Index) number ); break;
        case Offset:   offset = (Index) number; break;
        case Size:     count = (Index) number; break;
        case Encoding:
          encoding = matrixEncodingLetter(
            ggggxRuntimeEnumName( EnumGroupIndex::Encoding, (Int) number ) );
          break;
        default: break;
      }
    }

    // R is the universal register selector: numeric -> by index (hookNumber),
    // string -> by name here. L never selects; it only names (G30).
    void hookString() override {
      if ( code == Register )
        reg = machine->resolveRegisterByName( string );
      else if ( code == Encoding )
        encoding = matrixEncodingLetter( string.c_str() );
    }

    void hookFinish() override {
      if ( !reg ) {
        machine->outputFail( (Int) GGGFail::BufferNotFound );
        return;
      }

      Index total = reg->sizeScalar();
      Index start = ( offset < 0 || offset >= total ) ? 0 : offset;
      Index n = ( count < 0 ) ? ( total - start ) : count;
      if ( n > total - start ) n = total - start;

      machine->output( String( "G20 " ) );
      machine->output( (Char) Register );
      machine->outputInteger( reg->index );
      machine->output( (Char) EndArgument );
      machine->output( (Char) Offset );
      machine->outputInteger( start );
      machine->output( (Char) EndArgument );
      machine->output( (Char) Value );
      if ( encoding ) {
        String list( "0" );
        list += encoding;
        for ( Index i = 0; i < n; i++ )
          appendHexListItem( list, reg->readScalarFloat( start + i, 0 ), encoding );
        machine->output( list );
      } else {
        for ( Index i = 0; i < n; i++ ) {
          if ( i ) machine->output( (Char) Comma );
          machine->output( FormatNumber( reg->readScalarFloat( start + i, 0 ) ) );
        }
      }
      machine->output( (Char) End );
      machine->outputOK();
    }
  };
  using MatrixRead = MatrixReadT<>;

}; // namespace ggg
#endif
