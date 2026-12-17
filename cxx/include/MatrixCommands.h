#pragma once
#include "./Config.h"
#if GGGGX_ENABLE
#include "./Command.h"
#include "./Machine.h"
#include "./Matrix.h"
#include "./Format.h"
#include "./Operators.h"
#include "./gen/CommandConvention.h"
#include "./gen/Storage.h"
#include "./Regions.h"

namespace ggg {

  // Matrix command layer, mirroring ts/ggggx. Command names are GXCode('G') +
  // CommandConvention number (Write=20, Read=10). Data moves over the wire as
  // replayable writes: a G10 Read response IS a G20 Write the client can apply.
  // Arg codes: R register, P offset, S size/count, V data values (E encoding,
  // decimal-only for now). The register is resolved from the machine's table.

  // G20 -- write scalar values into a register's matrix starting at offset P.
  template <class T = DefaultTraits>
  class MatrixWriteT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    MatrixBaseT<T> * reg = nullptr;
    std::vector<Index> offset;       // P: component-first start coordinate
    DimType coord;                   // the cell the next value goes to
    bool started = false;            // first V value placed
    bool exhausted = false;          // walked off the end of the box
    OperatorId op = OperatorId::Set; // Q operator (default set)

    // The flat index of `c` (axis 0 unbounded, as TS DimOffset; any other axis
    // outside the matrix gives -1).
    Index flatIndex( const DimType &c ) const {
      Index flat = 0, mult = 1;
      for ( Index axis = 0; axis < (Index) c.size(); axis++ ) {
        const Index extent = axis < (Index) reg->dim.size() && reg->dim[axis] > 0 ? reg->dim[axis] : 1;
        if ( axis > 0 && ( c[axis] < 0 || c[axis] >= extent ) ) return -1;
        flat += c[axis] * mult;
        mult *= extent;
      }
      return flat;
    }

    // Step to the next cell of the box from P to the end of every axis,
    // wrapping each axis back to its own P (TS DimNext). False once past the end.
    bool advance() {
      const Index rank = (Index) coord.size();
      for ( Index axis = 0; axis < rank; axis++ ) {
        const Index extent = axis < (Index) reg->dim.size() && reg->dim[axis] > 0 ? reg->dim[axis] : 1;
        const Index start = axis < (Index) offset.size() ? offset[axis] : 0;
        if ( ++coord[axis] < extent ) return true;
        coord[axis] = start;
      }
      return false;
    }
  public:
    MatrixWriteT() {
      name = "G20";
      describe( "Write values into a register." );
      addArg( Register, "register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Offset, "start coordinate (component-first)", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Operator, "write operator (set/add/mult/...)", "",
        ArgumentKind::Enum, (Int) EnumGroupIndex::Operator );
      addArg( Value, "values to write", "comma-list:number;one-or-more", ArgumentKind::Number );
    }

    void hookCommand() override {
      reg = nullptr; offset.clear(); coord.clear(); started = false; exhausted = false;
      op = OperatorId::Set; okay = 1;
    }

    void hookCode() override {
      if ( code == Offset ) offset.clear();
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: reg = machine->getRegister( (Index) number ); break;
        case Offset:   offset.push_back( (Index) number ); break;
        case Operator:
          op = operatorIdByIndex( (Int) number );
          if ( op == OperatorId::Unknown ) okay = 0;
          break;
        case Value: {                // 'V' -- the values slot
          if ( !reg || exhausted ) break;
          // P is a coordinate: values fill the box from it to the end of every
          // axis, axis 0 fastest (mirrors TS MatrixWrite's DimNext walk).
          if ( !started ) {
            started = true;
            const Index rank = (Index) reg->dim.size() > (Index) offset.size()
              ? (Index) reg->dim.size() : (Index) offset.size();
            coord.assign( rank > 0 ? rank : 1, 0 );
            for ( Index axis = 0; axis < (Index) offset.size(); axis++ ) coord[axis] = offset[axis];
          } else if ( !advance() ) {
            exhausted = true;
            break;
          }
          const Index cell = flatIndex( coord );
          if ( cell < 0 || cell >= reg->sizeScalar() ) break;
          // Apply the operator: read the current cell, combine with the incoming
          // value, write back (mirrors TS OperatorApply in MatrixWrite).
          Number current = reg->readScalarFloat( cell, 0 );
          Number result;
          if ( applyOperator( op, current, number, result ) ) {
            reg->writeScalarFloat( result, cell );
          } else {
            okay = 0;                // unknown operator -> report failure
          }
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

  // Replayable output shared by G10 and G25 (mirrors MatrixReadCode in
  // ts/ggggx/MatrixRead.ts). Each region goes out in chunks of up to 128
  // values, each chunk split where a flat run would wrap an axis mid-way, as
  // one `G20 R# P<coordinate> V...` line per piece.
  template <class T>
  inline void outputReplayRegions( MachineT<T> *machine, MatrixBaseT<T> *reg,
                                   const Regions &regions ) {
    const Index chunk = 128;
    for ( const Region &region : regions ) {
      for ( Index chunkStart = region.start; chunkStart < region.end; chunkStart += chunk ) {
        const Index chunkEnd = chunkStart + chunk < region.end ? chunkStart + chunk : region.end;
        Index pos = chunkStart;
        while ( pos < chunkEnd ) {
          const Index pieceEnd = ReplayPieceEnd( reg->dim, pos, chunkEnd );
          machine->output( String( "G20 " ) );
          machine->output( (Char) Register );
          machine->outputInteger( reg->index );
          machine->output( (Char) EndArgument );
          machine->output( (Char) Offset );
          const DimType coord = ReplayCoord( reg->dim, pos );
          for ( Index i = 0; i < (Index) coord.size(); i++ ) {
            if ( i ) machine->output( (Char) Comma );
            machine->outputInteger( coord[i] );
          }
          machine->output( (Char) EndArgument );
          machine->output( (Char) Value );
          for ( Index i = pos; i < pieceEnd; i++ ) {
            if ( i > pos ) machine->output( (Char) Comma );
            machine->output( FormatNumber( reg->readScalarFloat( i, 0 ) ) );
          }
          machine->output( (Char) End );
          pos = pieceEnd;
        }
      }
    }
  }

  // A quoted string argument, escaping `"` and `\` as the TS formatter does.
  inline String quotedArgument( const String &value ) {
    String out( "\"" );
    for ( char c : value ) {
      if ( c == '"' || c == '\\' ) out += '\\';
      out += c;
    }
    out += '"';
    return out;
  }

  // The replayable G30 header for a matrix: index, name (when it has one),
  // size and storage (mirrors the header in MatrixReadCode).
  template <class T>
  inline String matrixHeaderLine( MatrixBaseT<T> *reg ) {
    String line( "G30 " );
    line += (Char) Register;
    line += std::to_string( (long) reg->index );
    if ( !reg->name.empty() ) {
      line += (Char) EndArgument;
      line += (Char) Alias;
      line += quotedArgument( reg->name );
    }
    line += (Char) EndArgument;
    line += (Char) Size;
    for ( Index i = 0; i < (Index) reg->dim.size(); i++ ) {
      if ( i ) line += (Char) Comma;
      line += std::to_string( (long) reg->dim[i] );
    }
    if ( reg->isNumberStorage() ) {
      line += (Char) EndArgument;
      line += (Char) Storage;
      line += quotedArgument( StorageDescriptors[0].name );
    }
    return line;
  }

  // G10 -- read a box of a register's matrix; respond with G20 writes the
  // client can replay. P is the box's corner and S its size per axis, both
  // component-first; a missing P axis is 0 and a missing S axis runs to the
  // end of that axis.
  template <class T = DefaultTraits>
  class MatrixReadT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;
    using Number = typename T::Number;

    MatrixBaseT<T> * reg = nullptr;
    std::vector<Index> offset;
    std::vector<Index> size;
  public:
    MatrixReadT() {
      name = "G10";
      describe( "Read a box of a register (responds with G20 writes)." );
      addArg( Register, "register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Offset, "box corner (component-first)", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Size, "box size per axis (component-first); missing axes run to the end", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      this->addResponse( "G20", "Replayable buffer write." );
      this->addResponse( "OK", "Buffer read successfully." );
    }

    void hookCommand() override { reg = nullptr; offset.clear(); size.clear(); okay = 1; }

    void hookCode() override {
      if ( code == Offset ) offset.clear();
      else if ( code == Size ) size.clear();
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: reg = machine->getRegister( (Index) number ); break;
        case Offset:   offset.push_back( (Index) number ); break;
        case Size:     size.push_back( (Index) number ); break;
        default: break;
      }
    }

    // R is the universal register selector: numeric -> by index (hookNumber),
    // string -> by name here. L never selects; it only names (G30).
    void hookString() override {
      if ( code == Register )
        reg = machine->resolveRegisterByName( string );
    }

    void hookFinish() override {
      if ( !reg ) {
        machine->outputFail( (Int) GGGFail::BufferNotFound );
        return;
      }
      outputReplayRegions<T>( machine, reg, BoxRegions( reg->dim, offset, size ) );
      machine->outputOK();
    }
  };
  using MatrixRead = MatrixReadT<>;

  // G25 -- report what changed in a matrix since the last G25 on it. Poll-based
  // (mirrors ts/ggggx/MatrixWatch.ts): the first G25 on a matrix, or one after
  // its shape or name changed, answers with the G30 header and all of it; later
  // ones answer with one G20 per region written since, and an idle matrix with
  // just OK. P/S limit a poll to a box, as in G10: changes outside it are kept
  // for a later poll.
  template <class T = DefaultTraits>
  class MatrixWatchT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;

    MatrixBaseT<T> * reg = nullptr;
    std::vector<Index> offset;
    std::vector<Index> size;
  public:
    MatrixWatchT() {
      name = "G25";
      describe( "Report what changed in a buffer since the last watch." );
      addArg( Register, "register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Offset, "window corner (component-first)", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Size, "window size per axis (component-first); missing axes run to the end", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      this->addResponse( "G30", "Replayable header, on the first watch or a shape change." );
      this->addResponse( "G20", "Replayable write, one per changed region." );
      this->addResponse( "OK", "Changes reported." );
    }

    void hookCommand() override { reg = nullptr; offset.clear(); size.clear(); okay = 1; }

    void hookCode() override {
      if ( code == Offset ) offset.clear();
      else if ( code == Size ) size.clear();
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: reg = machine->getRegister( (Index) number ); break;
        case Offset:   offset.push_back( (Index) number ); break;
        case Size:     size.push_back( (Index) number ); break;
        default: break;
      }
    }

    void hookString() override {
      if ( code == Register )
        reg = machine->resolveRegisterByName( string );
    }

    void hookFinish() override {
      if ( !reg ) {
        machine->outputFail( (Int) GGGFail::BufferNotFound, "Buffer not found." );
        return;
      }

      // A new watch or a changed shape restates the header and the whole matrix.
      const String header = matrixHeaderLine<T>( reg );
      const bool restate = !reg->watched || reg->watchSpec != header;
      if ( restate ) {
        reg->watched = true;
        reg->watchSpec = header;
        reg->dirty.clear();
        if ( reg->sizeScalar() > 0 ) reg->dirty.push_back( Region{ 0, reg->sizeScalar() } );
        machine->output( header );
        machine->output( (Char) End );
      }

      const Regions windows = BoxRegions( reg->dim, offset, size );
      Regions report;
      for ( const Region &window : windows ) RegionsClip( reg->dirty, window, report );
      for ( const Region &window : windows ) reg->dirty = RegionsSubtract( reg->dirty, window );

      outputReplayRegions<T>( machine, reg, report );
      machine->outputOK();
    }
  };
  using MatrixWatch = MatrixWatchT<>;

}; // namespace ggg
#endif
