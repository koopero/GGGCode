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
    bool repeat = false;             // G: tile V over the box (V after G only)
    bool early = false;              // a V came before the R it writes to
    std::vector<Number> tile;        // V values held for G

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

    // Put one value in the next cell of the box, combined by the Q operator.
    // False once the box is used up.
    bool writeNext( Number value ) {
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
        return false;
      }
      const Index cell = flatIndex( coord );
      if ( cell < 0 || cell >= reg->sizeScalar() ) return true;
      // Apply the operator: read the current cell, combine with the incoming
      // value, write back (mirrors TS OperatorApply in MatrixWrite).
      Number current = reg->readScalarFloat( cell, 0 );
      Number result;
      if ( applyOperator( op, current, value, result ) ) {
        reg->writeScalarFloat( result, cell );
      } else {
        okay = 0;                    // unknown operator -> report failure
      }
      return true;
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
      addArg( Repeat, "repeat values to size; give G before V", "", ArgumentKind::Boolean );
    }

    void hookDone() override { freeAll( offset, coord, tile ); }
    void hookCommand() override {
      reg = nullptr; offset.clear(); coord.clear(); started = false; exhausted = false;
      op = OperatorId::Set; okay = 1; repeat = false; early = false; tile.clear();
    }

    void hookCode() override {
      if ( code == Offset ) offset.clear();
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: reg = machine->getRegister( argIndex( number ) ); break;
        case Offset:   offset.push_back( argIndex( number ) ); break;
        case Operator:
          op = operatorIdByIndex( toInteger<Int>( number ) );
          if ( op == OperatorId::Unknown ) okay = 0;
          break;
        case Repeat: repeat = number != Number( 0 ); break;
        case Value: {                // 'V' -- the values slot
          if ( !reg ) { early = true; break; }
          // With G (given before V, as in TS) the values are held and tiled
          // over the box at the end.
          if ( repeat ) { if ( machine->hold( 2 * sizeof( Number ) ) ) tile.push_back( number ); break; }
          if ( !exhausted ) writeNext( number );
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
      if ( reg && okay && !tile.empty() ) {
        for ( size_t i = 0; okay && machine->work() && writeNext( tile[ i ] ); i = ( i + 1 ) % tile.size() ) { }
      }
      if ( !reg || early ) machine->outputFail( (Int) GGGFail::BufferNotFound );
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

  // floor( value * steps ), but a value that is a step short only by what text
  // (6 digits) or a fixed-point number loses is that step. Without it k/127
  // printed and read back is k - 1 for half of all k. Mirrors stepFloor in
  // ts/common/math.ts.
  template <typename N>
  inline long stepFloor( N value, int steps ) {
    return (long) NumberOps<N>::floor( value * N( steps ) + N( steps ) * NumberOps<N>::ratio( 1, 1048576 ) );
  }
  // A fixed-point k/steps is off by up to half a raw unit.
  template <typename Rep, std::int64_t Scale, typename Wide, bool F>
  inline long stepFloor( ScaledNumber<Rep, Scale, Wide, F> value, int steps ) {
    const Wide scaled = (Wide) value.raw() * steps + steps / 2;
    return (long) ( scaled >= 0 ? scaled / (Wide) Scale : -( ( (Wide) Scale - 1 - scaled ) / (Wide) Scale ) );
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
    else if ( norm ) q = value >= N( 1 ) ? max : stepFloor( value, (int) max );
    else q = value >= N( (int) max ) ? max : stepFloor( value, 1 );
    if ( q < 0 ) q = 0;
    if ( q > max ) q = max;
    static const char digits[] = "0123456789abcdef";
    if ( wide ) out += digits[ ( q >> 4 ) & 15 ];
    out += digits[ q & 15 ];
  }

  // Replayable output shared by G10 and G25 (mirrors MatrixReadCode in
  // ts/ggggx/MatrixRead.ts). Each region goes out in chunks of up to 128
  // values, each chunk split where a flat run would wrap an axis mid-way, as
  // one `G20 R# P<coordinate> V...` line per piece.
  template <class T>
  inline void outputReplayRegions( MachineT<T> *machine, MatrixBaseT<T> *reg,
                                   const Regions &regions, Char encoding = 0 ) {
    const Index chunk = 128;
    for ( const Region &region : regions ) {
      for ( Index chunkStart = region.start; chunkStart < region.end; chunkStart += chunk ) {
        const Index chunkEnd = chunkStart + chunk < region.end ? chunkStart + chunk : region.end;
        Index pos = chunkStart;
        while ( pos < chunkEnd ) {
          const Index pieceEnd = ReplayPieceEnd( reg->dim, pos, chunkEnd );
          // Stop between lines, never inside one a client may replay.
          if ( !machine->work( pieceEnd - pos ) ) return;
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
          if ( encoding ) {
            String list( "0" );
            list += encoding;
            for ( Index i = pos; i < pieceEnd; i++ )
              appendHexListItem( list, reg->readScalarFloat( i, 0 ), encoding );
            machine->output( list );
          } else {
            for ( Index i = pos; i < pieceEnd; i++ ) {
              if ( i > pos ) machine->output( (Char) Comma );
              machine->output( FormatNumber( reg->readScalarFloat( i, 0 ) ) );
            }
          }
          machine->output( (Char) End );
          pos = pieceEnd;
        }
      }
    }
  }

  // Reserve memory and pay for the runs of a P/S box: up to one per row.
  template <class T>
  inline bool holdBox( MachineT<T> *machine, MatrixBaseT<T> *reg,
                       const std::vector<Index> &offset, const std::vector<Index> &size ) {
    if ( offset.empty() && size.empty() ) return true;       // one run
    const Index rows = reg->sizeVec();
    return machine->hold( 2 * (size_t) rows * sizeof( Region ) ) && machine->work( rows );
  }

  // A quoted string argument, escaped as the TS formatter does (JSON).
  inline String quotedArgument( const String &value ) {
    String out( "\"" );
    for ( char c : value ) {
      static const char digits[] = "0123456789abcdef";
      if ( c == '"' || c == '\\' ) { out += '\\'; out += c; }
      else if ( c == '\n' ) out += "\\n";
      else if ( c == '\r' ) out += "\\r";
      else if ( c == '\t' ) out += "\\t";
      else if ( c == '\b' ) out += "\\b";
      else if ( c == '\f' ) out += "\\f";
      else if ( (unsigned char) c < 0x20 ) {
        out += "\\u00";
        out += digits[ c >> 4 ];
        out += digits[ c & 15 ];
      } else out += c;
    }
    out += '"';
    return out;
  }

  // The replayable G30 header for a matrix: index, name (when it has one),
  // size and storage (mirrors the header in MatrixReadCode). A G30
  // leaves an axis S doesn't mention alone, so a copy with `rank` axes has to be
  // told which of them are now 1.
  template <class T>
  inline String matrixHeaderLine( MatrixBaseT<T> *reg, size_t rank = 0 ) {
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
    for ( size_t i = reg->dim.size(); i < rank; i++ ) line += i ? ",1" : "1";
    if ( const char *storage = reg->storageName() ) {
      line += (Char) EndArgument;
      line += (Char) Storage;
      line += quotedArgument( storage );
    }
    return line;
  }

  // G10 -- read a box of a register's matrix; respond with G20 writes the
  // client can replay. P is the box's corner and S its size per axis, both
  // component-first; a missing P axis is 0 and a missing S axis runs to the
  // end of that axis.
  // The wire encoding a matrix's storage reads out in by default (TS takes
  // storage.encoding): a hex-list letter for the 8-bit storages, 0 (decimal)
  // otherwise.
  template <class T>
  inline Char storageEncoding( MatrixBaseT<T> *reg ) {
    const char *name = reg->storageName();
    if ( !name ) return 0;
    for ( Index i = 0; i < StorageDescriptorCount; i++ ) {
      if ( String( name ) != StorageDescriptors[i].name ) continue;
      const Char letter = StorageDescriptors[i].encoding;
      switch ( letter ) {
        case HexEncodings::HexNorm2: case HexEncodings::HexNorm1:
        case HexEncodings::HexList2: case HexEncodings::HexList1:
          return letter;
        default: return 0;
      }
    }
    return 0;
  }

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
    Char encoding = 0;               // hex-list letter from E; 0 = the storage's
    bool hasEncoding = false;
  public:
    MatrixReadT() {
      name = "G10";
      describe( "Read a box of a register (responds with G20 writes)." );
      addArg( Register, "register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Offset, "box corner (component-first)", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Encoding, "wire encoding (index or name); default the storage's", "", ArgumentKind::Enum,
        (Int) EnumGroupIndex::Encoding );
      addArg( Size, "box size per axis (component-first); missing axes run to the end", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      this->addResponse( "G20", "Replayable buffer write." );
      this->addResponse( "OK", "Buffer read successfully." );
    }

    void hookDone() override { freeAll( offset, size ); }
    void hookCommand() override { reg = nullptr; offset.clear(); size.clear(); encoding = 0; hasEncoding = false; okay = 1; }

    void hookCode() override {
      if ( code == Offset ) offset.clear();
      else if ( code == Size ) size.clear();
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: reg = machine->getRegister( argIndex( number ) ); break;
        case Offset:   offset.push_back( argIndex( number ) ); break;
        case Size:     size.push_back( argIndex( number ) ); break;
        case Encoding:
          encoding = matrixEncodingLetter(
            ggggxRuntimeEnumName( EnumGroupIndex::Encoding, toInteger<Int>( number ) ) );
          hasEncoding = true;
          break;
        default: break;
      }
    }

    // R is the universal register selector: numeric -> by index (hookNumber),
    // string -> by name here. L never selects; it only names (G30).
    void hookString() override {
      if ( code == Register )
        reg = machine->resolveRegisterByName( string );
      else if ( code == Encoding ) {
        encoding = matrixEncodingLetter( string.c_str() );
        hasEncoding = true;
      }
    }

    void hookFinish() override {
      if ( !reg ) {
        machine->outputFail( (Int) GGGFail::BufferNotFound );
        return;
      }
      if ( !holdBox( machine, reg, offset, size ) ) return;
      outputReplayRegions<T>( machine, reg, BoxRegions( reg->dim, offset, size ),
        hasEncoding ? encoding : storageEncoding( reg ) );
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
    Char encoding = 0;               // hex-list letter from E; 0 = the storage's
    bool hasEncoding = false;
  public:
    MatrixWatchT() {
      name = "G25";
      describe( "Report what changed in a buffer since the last watch." );
      addArg( Register, "register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Encoding, "wire encoding (index or name); default the storage's", "", ArgumentKind::Enum,
        (Int) EnumGroupIndex::Encoding );
      addArg( Offset, "window corner (component-first)", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Size, "window size per axis (component-first); missing axes run to the end", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      this->addResponse( "G30", "Replayable header, on the first watch or a shape change." );
      this->addResponse( "G20", "Replayable write, one per changed region." );
      this->addResponse( "OK", "Changes reported." );
    }

    void hookDone() override { freeAll( offset, size ); }
    void hookCommand() override { reg = nullptr; offset.clear(); size.clear(); encoding = 0; hasEncoding = false; okay = 1; }

    void hookCode() override {
      if ( code == Offset ) offset.clear();
      else if ( code == Size ) size.clear();
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: reg = machine->getRegister( argIndex( number ) ); break;
        case Offset:   offset.push_back( argIndex( number ) ); break;
        case Size:     size.push_back( argIndex( number ) ); break;
        case Encoding:
          encoding = matrixEncodingLetter(
            ggggxRuntimeEnumName( EnumGroupIndex::Encoding, toInteger<Int>( number ) ) );
          hasEncoding = true;
          break;
        default: break;
      }
    }

    void hookString() override {
      if ( code == Register )
        reg = machine->resolveRegisterByName( string );
      else if ( code == Encoding ) {
        encoding = matrixEncodingLetter( string.c_str() );
        hasEncoding = true;
      }
    }

    void hookFinish() override {
      if ( !reg ) {
        machine->outputFail( (Int) GGGFail::BufferNotFound, "Buffer not found." );
        return;
      }

      // A new watch or a changed shape restates the header and the whole matrix.
      const String header = matrixHeaderLine<T>( reg );
      if ( !reg->watched || reg->watchSpec.size() < header.size() ) {
        MemoryCharge charge;
        const size_t cells = (size_t) reg->sizeScalar();
        const size_t regions = cells / 2 + 1 < MaxRegions ? cells / 2 + 1 : MaxRegions;
        if ( !charge.add( machine->memory, MemoryPool::Matrix, regions * sizeof( Region ) + header.size() ) ) {
          machine->outputFail( (Int) GGGFail::LimitExceeded, "out of memory" );
          return;
        }
        reg->watchCharge.swap( charge );
      }
      const bool restate = !reg->watched || reg->watchSpec != header;
      if ( restate ) {
        reg->watched = true;
        reg->watchSpec = header;
        reg->dirty.clear();
        if ( reg->sizeScalar() > 0 ) reg->dirty.push_back( Region{ 0, reg->sizeScalar() } );
        machine->output( reg->dim.size() < reg->watchRank ? matrixHeaderLine<T>( reg, reg->watchRank ) : header );
        machine->output( (Char) End );
        reg->watchRank = reg->dim.size();
      }

      if ( !holdBox( machine, reg, offset, size ) ) return;
      const Regions windows = BoxRegions( reg->dim, offset, size );
      Regions report;
      if ( !machine->work( (std::int64_t) windows.size() * ( reg->dirty.size() + 16 ) / 16 ) ) return;
      for ( const Region &window : windows ) RegionsClip( reg->dirty, window, report );
      for ( const Region &window : windows ) reg->dirty = RegionsSubtract( reg->dirty, window );

      outputReplayRegions<T>( machine, reg, report, hasEncoding ? encoding : storageEncoding( reg ) );
      machine->outputOK();
    }
  };
  using MatrixWatch = MatrixWatchT<>;

  // A matrix in one of the integer storages of ggggx.storage (UNorm8, Norm16,
  // Uint8...). Wire values are scaled by the storage's norm1, clamped to its
  // range and floored on write, and divided back out on read -- as
  // StorageValueNorm / StorageNormValue in ts/ggggx/Storage.ts.
  template <typename S, class T = DefaultTraits>
  class StoredMatrixT : public MatrixBaseT<T> {
    using Base = MatrixBaseT<T>;
  public:
    using Number = typename T::Number;
    using Base::dim; using Base::size; using Base::scalarSize;
    const StorageDescriptor * descriptor;
    S * data = nullptr;

    StoredMatrixT( DimType _dim, const StorageDescriptor * d ) : descriptor( d ) {
      dim = _dim;
      size = DimSize( dim );
      scalarSize = sizeof( S );
    }

    const char* storageName() const override { return descriptor->name; }

    bool allocate() override {
      if ( !data ) data = (S*) calloc( size > 0 ? size : 1, sizeof( S ) );
      return !!data;
    }

    void release() override { free( data ); data = nullptr; }

    bool reshape( const DimType & newDim ) override {
      if ( this->locked ) return false;
      const Index newSize = DimSize( newDim );
      S * next = (S*) calloc( newSize > 0 ? newSize : 1, sizeof( S ) );
      if ( !next ) return false;
      if ( data ) {
        DimCopyCells( dim, newDim, [&]( Index from, Index to ) { next[to] = data[from]; } );
        free( data );
      }
      data = next;
      dim = newDim;
      size = newSize;
      this->setChanged();
      return true;
    }

    Number readScalarFloat( Index index, Number defaultValue = 0 ) const override {
      if ( index < 0 || index >= size || !data ) return defaultValue;
      return Number( (int) data[index] ) / Number( (int) descriptor->norm1 );
    }

    bool readScalarChecked( Index index, Number &out ) const override {
      if ( index < 0 || index >= size || !data ) return false;
      out = readScalarFloat( index );
      return true;
    }

    void writeScalarFloat( Number value, Index index ) override {
      if ( index < 0 || index >= size || !data ) return;
      const long lo = (long) descriptor->rangeMin, hi = (long) descriptor->rangeMax;
      const Number scaled = value * Number( (int) descriptor->norm1 );
      long q;
      if ( !( value == value ) ) q = 0;                        // NaN, as in TS
      else if ( !( scaled > Number( (int) lo ) ) ) q = lo;
      else if ( !( scaled < Number( (int) hi ) ) ) q = hi;
      else {
        q = stepFloor( value, (int) descriptor->norm1 );
        if ( q > hi ) q = hi;
      }
      const S next = (S) q;
      if ( this->watched && !( data[index] == next ) ) this->markDirty( index );
      data[index] = next;
    }
  };

  // The ggggx.storage entry for a T argument: by index or by name.
  inline const StorageDescriptor * storageByIndex( Index index ) {
    for ( Index i = 0; i < StorageDescriptorCount; i++ )
      if ( StorageDescriptors[i].index == index ) return &StorageDescriptors[i];
    return nullptr;
  }

  inline const StorageDescriptor * storageByName( const String &name ) {
    for ( Index i = 0; i < StorageDescriptorCount; i++ )
      if ( name == StorageDescriptors[i].name ) return &StorageDescriptors[i];
    return nullptr;
  }

  // A new zeroed matrix of a storage, owned by the machine; nullptr if the
  // storage has no C++ element type here or memory runs out.
  template <class T>
  inline MatrixBaseT<T> * newStoredMatrix( const StorageDescriptor * d, const DimType &dim ) {
    using Number = typename T::Number;
    const String cxx( d->cxxStorage );
    MatrixBaseT<T> * m = nullptr;
    if ( d->index == 0 )             m = new Matrix<Number, false, T>( dim );
    else if ( cxx == "uint8_t" )     m = new StoredMatrixT<uint8_t, T>( dim, d );
    else if ( cxx == "int8_t" )      m = new StoredMatrixT<int8_t, T>( dim, d );
    else if ( cxx == "int16_t" )     m = new StoredMatrixT<int16_t, T>( dim, d );
    else if ( cxx == "uint16_t" )    m = new StoredMatrixT<uint16_t, T>( dim, d );
    if ( !m ) return nullptr;
    if ( !m->allocate() ) { delete m; return nullptr; }
    m->machineCreated = true;
    return m;
  }

  // G30 -- create a matrix register, or reshape / restore / rename one (mirrors
  // ts/ggggx/MatrixInit.ts). R selects (index or name); with no R, L is the
  // name to create or find. S gives the size per axis, component-first (a
  // missing or zero axis keeps the current extent, trailing 1s are dropped);
  // T the storage. A reshape keeps every cell inside both shapes. A host's
  // matrix can only be reshaped in place, and only if the machine allocated
  // its memory, and a locked one (MatrixBase::locked) not at all; anything
  // else fails with LimitExceeded, as does a buffer past
  // limits.maxRegisterSize or a new one past limits.maxRegisters.
  template <class T = DefaultTraits>
  class MatrixInitT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::code; using Base::number;
    using Base::string;  using Base::okay;  using Base::name;
    using Base::describe; using Base::addArg;

    bool byName = false;
    String selectName;
    Index selectIndex = -1;
    String newName;
    bool hasNewName = false;
    std::vector<Index> dims;
    const StorageDescriptor * storage = nullptr;
    bool badStorage = false;
    std::vector<typename T::Number> values; // V: written from cell 0 after the reshape
    bool hasValues = false;
    bool repeat = false;                    // G: tile V over the whole buffer
  public:
    MatrixInitT() {
      name = "G30";
      this->keeps = 2 * sizeof( Number );
      describe( "Create or reshape a buffer." );
      addArg( Register, "register index or name", "", ArgumentKind::Reference,
        (Int) EnumGroupIndex::MatrixRegister );
      addArg( Storage, "storage type", "", ArgumentKind::Enum, (Int) EnumGroupIndex::Storage );
      addArg( Size, "dimensions (component-first)", "comma-list:axes=C,X,Y,Z", ArgumentKind::Number );
      addArg( Alias, "buffer name", "", ArgumentKind::String );
      addArg( Value, "values to write from the first cell; with no S, a new buffer takes one cell per value",
        "comma-list:number;one-or-more", ArgumentKind::Number );
      addArg( Repeat, "repeat V to fill the buffer", "", ArgumentKind::Boolean );
    }

    void hookDone() override { freeAll( selectName, newName, dims, values ); reserved.clear(); }
    void hookCommand() override {
      byName = false; selectName.clear(); selectIndex = -1;
      newName.clear(); hasNewName = false; dims.clear();
      storage = nullptr; badStorage = false; okay = 1;
      values.clear(); hasValues = false; repeat = false;
    }

    void hookCode() override {
      if ( code == Size ) dims.clear();
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: byName = false; selectIndex = argIndex( number ); break;
        case Size: {
          // Whole numbers of at least 1, as in TS.
          const Index d = argIndex( number );
          dims.push_back( d < 1 ? 1 : d );
          break;
        }
        case Storage:
          storage = storageByIndex( argIndex( number ) );
          badStorage = !storage;
          break;
        // V is held until the end, so its place on the line doesn't matter.
        case Value: values.push_back( number ); hasValues = true; break;
        case Repeat: repeat = number != Number( 0 ); break;
        default: break;
      }
    }

    void hookString() override {
      if ( code == Register ) { byName = true; selectName = string; }
      else if ( code == Alias ) { newName = string; hasNewName = true; }
      else if ( code == Storage ) { storage = storageByName( string ); badStorage = !storage; }
    }

    using Number = typename T::Number;

    void hookFinish() override {
      auto *registers = machine->registers;
      const MachineLimits &limits = machine->limits;

      MatrixBaseT<T> * reg = nullptr;
      if ( byName ) reg = machine->resolveRegisterByName( selectName );
      else if ( selectIndex >= 0 ) reg = registers->getByIndex( selectIndex );
      else if ( hasNewName ) reg = registers->getByName( newName );

      if ( badStorage ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "unknown storage" );
        return;
      }

      // With no S, a new buffer is as long as its V.
      if ( !reg && dims.empty() && hasValues ) dims.push_back( (Index) values.size() );

      // The requested shape: a missing axis keeps the current extent.
      DimType dim;
      const Index rank = (Index) ( reg && reg->dim.size() > dims.size() ? reg->dim.size() : dims.size() );
      for ( Index d = 0; d < rank; d++ ) {
        const Index current = reg && d < (Index) reg->dim.size() && reg->dim[d] >= 1 ? reg->dim[d] : 1;
        dim.push_back( d < (Index) dims.size() ? dims[d] : current );
      }
      while ( dim.size() > 1 && dim.back() == 1 ) dim.pop_back();
      const Index size = DimSize( dim );

      if ( limits.maxAxes && (Index) dim.size() > limits.maxAxes ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "too many axes" );
        return;
      }
      if ( size == std::numeric_limits<Index>::max()
        || ( limits.maxRegisterSize && size > limits.maxRegisterSize ) ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "buffer too large" );
        return;
      }

      if ( !reg ) {
        // Registers are a dense list here: a new one takes the next index.
        if ( !byName && selectIndex >= 0 && selectIndex != registers->count() ) {
          machine->outputFail( (Int) GGGFail::BufferNotFound, "Buffer not found." );
          return;
        }
        if ( limits.maxRegisters && registers->count() >= limits.maxRegisters ) {
          machine->outputFail( (Int) GGGFail::LimitExceeded, "too many buffers" );
          return;
        }
        if ( !machine->work( size ) ) return;
        const StorageDescriptor * kind = storage ? storage : &StorageDescriptors[0];
        const String & finalName = hasNewName ? newName : selectName;
        if ( !reserve( size, scalarBytes( kind ), finalName ) ) return;
        MatrixBaseT<T> * m = newStoredMatrix<T>( kind, dim );
        if ( !m ) {
          machine->outputFail( (Int) GGGFail::LimitExceeded, "buffer too large" );
          return;
        }
        m->charge.swap( reserved );
        m->name = byName ? selectName : newName;
        machine->addRegister( m );
        reg = m;
      } else {
        const char * currentStorage = reg->storageName();
        const bool sameStorage = !storage || ( currentStorage && String( currentStorage ) == storage->name );
        const bool sameDim = reg->dim == dim;
        if ( reg->locked && !( sameStorage && sameDim ) ) {
          machine->outputFail( (Int) GGGFail::LimitExceeded, "buffer is locked" );
          return;
        }
        const bool renames = hasNewName && reg->name != newName;
        // Old and new are both in memory while the cells move across, so the
        // whole new size has to fit beside the old one.
        const bool resizes = !sameStorage || !sameDim;
        if ( resizes && !machine->work( (std::int64_t) size + reg->sizeScalar() ) ) return;
        if ( resizes || ( renames && reg->machineCreated ) ) {
          const size_t scalar = sameStorage ? (size_t) reg->scalarSize : scalarBytes( storage );
          if ( !reserve( resizes ? size : 0, scalar, hasNewName ? newName : reg->name ) ) return;
        }
        if ( resizes || renames ) reg->keepHostState();
        if ( sameStorage && !sameDim ) {
          if ( !reg->reshape( dim ) ) {
            machine->outputFail( (Int) GGGFail::LimitExceeded, "buffer cannot be reshaped" );
            return;
          }
          reg->charge.swap( reserved );
        } else if ( !sameStorage ) {
          if ( !reg->machineCreated ) {
            machine->outputFail( (Int) GGGFail::LimitExceeded, "buffer cannot change storage" );
            return;
          }
          MatrixBaseT<T> * m = newStoredMatrix<T>( storage, dim );
          if ( !m ) {
            machine->outputFail( (Int) GGGFail::LimitExceeded, "buffer too large" );
            return;
          }
          DimCopyCells( reg->dim, dim, [&]( Index from, Index to ) {
            m->writeScalarFloat( reg->readScalarFloat( from, 0 ), to );
          } );
          m->name = reg->name;
          m->watchRank = reg->watchRank;
          m->charge.swap( reserved );
          MatrixBaseT<T> * old = registers->replace( reg->index, m );
          if ( old ) { old->release(); delete old; }
          reg = m;
        }
      }

      if ( hasNewName && reg->name != newName ) registers->setItemName( reg, newName );

      // The same write as `G20 R<buffer> V...` (G1 to tile), after the
      // reshape: from cell 0 in flat order, which is G20's walk from P0.
      if ( hasValues ) {
        const Index cells = reg->sizeScalar();
        const Index count = (Index) values.size();
        for ( Index i = 0; i < cells && ( repeat || i < count ) && machine->work(); i++ )
          reg->writeScalarFloat( values[ i % count ], i );
      }
      machine->outputOK();
    }

  private:
    MemoryCharge reserved;           // for the buffer being made

    static size_t scalarBytes( const StorageDescriptor * d ) {
      if ( d->index == 0 ) return sizeof( Number );
      return String( d->cxxStorage ).find( "16" ) != String::npos ? 2 : 1;
    }

    // Take a buffer's memory from the budget before making it; reports when
    // there is too little.
    bool reserve( Index size, size_t scalar, const String &bufferName ) {
      reserved.clear();
      if ( reserved.add( machine->memory, MemoryPool::Matrix, matrixBytes( size, scalar, bufferName ) ) )
        return true;
      machine->outputFail( (Int) GGGFail::LimitExceeded, "out of memory" );
      return false;
    }
  };
  using MatrixInit = MatrixInitT<>;

  // G1 -- list the matrix registers: a G-1 line, then one replayable G30
  // header per register (index, name, size, storage), as in TS MatrixList.
  template <class T = DefaultTraits>
  class MatrixListT : public CommandTypeT<T> {
    using Base = CommandTypeT<T>;
    using Base::machine; using Base::name; using Base::describe;
  public:
    MatrixListT() {
      name = "G1";
      describe( "List buffers" );
      this->addResponse( "G-1", "Matrix rows listed." );
      this->addResponse( "G30", "Replayable header, one per buffer." );
      this->addResponse( "OK", "Buffers listed successfully." );
    }

    void hookFinish() override {
      machine->output( String( "G-1; List buffers" ) );
      machine->output( (Char) End );
      auto *registers = machine->registers;
      for ( Index i = 0; i < registers->count(); i++ ) {
        MatrixBaseT<T> * reg = registers->getByIndex( i );
        if ( !reg ) continue;
        machine->output( matrixHeaderLine<T>( reg ) );
        machine->output( (Char) End );
      }
      machine->outputOK();
    }
  };
  using MatrixList = MatrixListT<>;

}; // namespace ggg
#endif
