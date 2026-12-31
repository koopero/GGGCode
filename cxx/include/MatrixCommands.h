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

  // Steps through the cells that values fill: the box from a start coordinate P
  // to the end of every axis, axis 0 fastest, wrapping each axis back to its own
  // P (mirrors the DimNext walk in ts/ggggx/MatrixWrite.ts).
  template <class T>
  class CellWalkT {
    DimType coord;
    bool started = false;

    static Index extent( const MatrixBaseT<T> *reg, Index axis ) {
      return axis < (Index) reg->dim.size() && reg->dim[axis] > 0 ? reg->dim[axis] : 1;
    }

  public:
    void restart() { started = false; }
    void clear() { started = false; freeAll( coord ); }

    // Go to the next cell. False once past the end. The cell is a flat index,
    // or -1 outside the matrix: axis 0 is unbounded, as in TS DimOffset, and a
    // coordinate outside any other axis is no cell.
    bool next( const MatrixBaseT<T> *reg, const std::vector<Index> &offset, Index &cell ) {
      const Index given = (Index) offset.size();
      Index rank = (Index) reg->dim.size();
      if ( rank < given ) rank = given;
      if ( rank < 1 ) rank = 1;
      const auto start = [&]( Index axis ) { return axis < given ? offset[axis] : 0; };
      if ( !started ) {
        started = true;
        coord.assign( rank, 0 );
        for ( Index axis = 0; axis < given; axis++ ) coord[axis] = offset[axis];
      } else {
        Index axis = 0;
        while ( axis < rank && ++coord[axis] >= extent( reg, axis ) ) { coord[axis] = start( axis ); axis++; }
        if ( axis == rank ) return false;
      }
      cell = 0;
      Index mult = 1;
      for ( Index axis = 0; axis < rank; axis++ ) {
        const Index size = extent( reg, axis );
        if ( axis > 0 && ( coord[axis] < 0 || coord[axis] >= size ) ) { cell = -1; return true; }
        cell += coord[axis] * mult;
        mult *= size;
      }
      if ( cell < 0 || cell >= reg->sizeScalar() ) cell = -1;
      return true;
    }
  };

  // Go through the cells that `most` answers fill from `offset` on, up to the
  // first place outside the matrix, and answer how many there were.
  template <class T, class F>
  inline Index forEachCell( const MatrixBaseT<T> *reg, const std::vector<Index> &offset, Index most, F &&give ) {
    CellWalkT<T> walk;
    Index cell, count = 0;
    while ( count < most && walk.next( reg, offset, cell ) && cell >= 0 ) give( count++, cell );
    return count;
  }

  // Put `count` texts, textAt( i ), in the cells from `offset` on, all or
  // nothing; `fill` empties the cells after them. False when something can't go
  // in, which has been reported. Mirrors MatrixFillText in ts/ggggx/MatrixWrite.ts.
  template <class T, class F>
  inline bool matrixFillText( MachineT<T> *machine, MatrixBaseT<T> *reg, const std::vector<Index> &offset,
      Index count, bool fill, F &&textAt ) {
    const Index most = fill ? reg->sizeScalar() : count;
    const size_t longest = (size_t) reg->longestText();
    std::int64_t units = 0;
    size_t bytes = 0, before = 0;
    bool fits = true;
    forEachCell( reg, offset, most, [&]( Index i, Index cell ) {
      const size_t size = i < count ? textAt( i ).size() : 0;
      if ( longest && size > longest ) fits = false;
      units += 1 + (std::int64_t) ( size >> 3 );
      bytes += size;
      before += reg->readText( cell )->size();
    } );
    if ( !fits ) { machine->failText( TextFails::TooLong ); return false; }
    if ( !machine->work( units ) ) return false;
    if ( bytes > before && !reg->charge.add( machine->memory, MemoryPool::Matrix, bytes - before ) ) {
      machine->failText( TextFails::OutOfMemory );
      return false;
    }
    const String none;
    forEachCell( reg, offset, most, [&]( Index i, Index cell ) { reg->writeText( i < count ? textAt( i ) : none, cell ); } );
    if ( bytes < before ) reg->charge.giveBack( before - bytes );
    return true;
  }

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
    CellWalkT<T> walk;               // to the cell the next value goes in
    bool exhausted = false;          // walked off the end of the box
    OperatorId op = OperatorId::Set; // Q operator (default set)
    bool repeat = false;             // G: tile V over the box (V after G only)
    bool written = false;            // there was a V
    bool early = false;              // the last V came before the R it writes to
    std::vector<Number> tile;        // V values held for G
    std::vector<String> textTile;    // the same for a matrix of text
    const char * textFailure = nullptr; // why a text matrix refused a value

    // Step to the cell the next value goes in, -1 when it lies outside the
    // matrix. False once the box is used up.
    bool nextCell( Index & cell ) {
      if ( walk.next( reg, offset, cell ) ) return true;
      exhausted = true;
      return false;
    }

    // Put one text in the next cell; nullptr is a number, which a matrix of
    // text refuses. False once the box is used up or the value can't go in.
    bool writeNextText( const String * value ) {
      Index cell;
      if ( !nextCell( cell ) ) return false;
      textFailure = machine->writeText( reg, cell, value );
      return !textFailure;
    }

    // Put one value in the next cell of the box, combined by the Q operator.
    // False once the box is used up.
    bool writeNext( Number value ) {
      Index cell;
      if ( !nextCell( cell ) ) return false;
      if ( cell < 0 ) return true;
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

    // Tile the values held for G over the box.
    void writeTile() {
      if ( reg && !tile.empty() ) {
        const auto before = okay;    // an earlier V's failure doesn't stop this one
        okay = 1;
        for ( size_t i = 0; okay && machine->work() && writeNext( tile[ i ] ); i = ( i + 1 ) % tile.size() ) { }
        okay = okay && before;
      }
      if ( reg && !textTile.empty() && !textFailure ) {
        for ( size_t i = 0; machine->work() && writeNextText( &textTile[ i ] ); i = ( i + 1 ) % textTile.size() ) { }
      }
      tile.clear();
      textTile.clear();
    }

    // One V value for a matrix of text; nullptr is a number.
    void takeText( const String * value ) {
      if ( op != OperatorId::Set ) { okay = 0; return; }     // text can only be set
      if ( textFailure ) return;
      if ( !repeat ) { if ( !exhausted ) writeNextText( value ); }
      else if ( value ) textTile.push_back( *value );
      else textFailure = TextFails::NotText;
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

    void hookDone() override { walk.clear(); freeAll( offset, tile, textTile ); }
    void hookCommand() override {
      reg = nullptr; offset.clear(); walk.restart(); exhausted = false;
      op = OperatorId::Set; okay = 1; repeat = false; written = early = false; tile.clear();
      textTile.clear(); textFailure = nullptr;
    }

    void hookCode() override {
      writeTile();                   // a V before this one is complete
      if ( code == Offset ) offset.clear();
      // Each V starts again from P, in the buffer R names by then, as in TS.
      if ( code == Value ) {
        walk.restart();
        exhausted = false;
        written = true;
        early = !reg;
      }
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: reg = machine->getRegister( refIndex( number ) ); break;
        case Offset:   offset.push_back( argIndex( number ) ); break;
        case Operator:
          op = operatorIdByIndex( (Int) refIndex( number ) );   // the last Q counts
          break;
        case Repeat: repeat = number != Number( 0 ); break;
        case Value: {                // 'V' -- the values slot
          if ( !reg ) break;
          if ( reg->holdsText() ) { takeText( nullptr ); break; }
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
      }
      // A matrix of numbers passes over text.
      else if ( code == Value && reg && reg->holdsText() )
        takeText( &string );
    }

    void hookFinish() override {
      writeTile();
      if ( written ? early : !reg ) machine->outputFail( (Int) GGGFail::BufferNotFound );
      else if ( !okay || op == OperatorId::Unknown ) machine->outputFail( (Int) GGGFail::BadOperator );
      else if ( textFailure ) machine->failText( textFailure );
      else machine->outputOK();
    }
  };
  using MatrixWrite = MatrixWriteT<>;

  // Bytes of text a replayable line may carry, so that it stays well inside
  // limits.maxLineLength. A longer text has a line to itself.
  constexpr size_t ReplayLineText = 4096;

  // Where a line of texts that starts at `start` has to end; `units` is the work
  // in it, one for every 8 bytes of each text.
  template <class T>
  inline Index ReplayTextEnd( const MatrixBaseT<T> *reg, Index start, Index end, Index &units ) {
    size_t bytes = 0;
    units = 0;
    for ( Index i = start; i < end; i++ ) {
      const size_t length = reg->readText( i )->size();
      bytes += length;
      if ( bytes > ReplayLineText && i > start ) return i;
      units += (Index) ( length >> 3 );
    }
    return end;
  }

  // Replayable output shared by G10 and G25 (mirrors MatrixReadCode in
  // ts/ggggx/MatrixRead.ts). Each region goes out in chunks of up to 128
  // values, each chunk split where a flat run would wrap an axis mid-way, as
  // one `G20 R# P<coordinate> V...` line per piece.
  template <class T>
  inline void outputReplayRegions( MachineT<T> *machine, MatrixBaseT<T> *reg,
                                   const Regions &regions, Char encoding = 0 ) {
    const Index chunk = 128;
    const bool texts = reg->holdsText();
    for ( const Region &region : regions ) {
      for ( Index chunkStart = region.start; chunkStart < region.end; chunkStart += chunk ) {
        const Index chunkEnd = chunkStart + chunk < region.end ? chunkStart + chunk : region.end;
        Index pos = chunkStart;
        while ( pos < chunkEnd ) {
          Index pieceEnd = ReplayPieceEnd( reg->dim, pos, chunkEnd ), units = 0;
          if ( texts ) pieceEnd = ReplayTextEnd( reg, pos, pieceEnd, units );
          // Stop between lines, never inside one a client may replay.
          if ( !machine->work( pieceEnd - pos + units ) ) return;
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
          if ( texts ) {               // always quoted, whatever E asks for
            for ( Index i = pos; i < pieceEnd; i++ ) {
              if ( i > pos ) machine->output( (Char) Comma );
              machine->output( FormatString( *reg->readText( i ) ) );
            }
          } else if ( encoding ) {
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
      line += FormatString( reg->name );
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
      line += FormatString( storage );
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
        case Register: reg = machine->getRegister( refIndex( number ) ); break;
        case Offset:   offset.push_back( argIndex( number ) ); break;
        case Size:     size.push_back( argIndex( number ) ); break;
        case Encoding:
          encoding = hexEncodingLetter( toInteger<Int>( number ) );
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
        encoding = hexEncodingLetter( string );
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
        case Register: reg = machine->getRegister( refIndex( number ) ); break;
        case Offset:   offset.push_back( argIndex( number ) ); break;
        case Size:     size.push_back( argIndex( number ) ); break;
        case Encoding:
          encoding = hexEncodingLetter( toInteger<Int>( number ) );
          hasEncoding = true;
          break;
        default: break;
      }
    }

    void hookString() override {
      if ( code == Register )
        reg = machine->resolveRegisterByName( string );
      else if ( code == Encoding ) {
        encoding = hexEncodingLetter( string );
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

  // As above, also reading "Text(16)": Text with a longest length, which goes in
  // `longest` (0 for any length). Only what holds text should ask here.
  inline const StorageDescriptor * storageByName( const String &name, Index &longest ) {
    longest = 0;
    #if GGGAX_ENABLE
    const String open( "Text(" );
    if ( name.compare( 0, open.size(), open ) == 0 ) {
      Index most = 0;
      size_t at = open.size();
      while ( at < name.size() && at < open.size() + 9 && name[at] >= ( most ? '0' : '1' ) && name[at] <= '9' )
        most = most * 10 + ( name[at++] - '0' );
      if ( !most || at + 1 != name.size() || name[at] != ')' ) return nullptr;
      longest = most;
      return storageByName( String( "Text" ) );
    }
    #endif
    return storageByName( name );
  }

  // A new zeroed matrix of a storage, owned by the machine; nullptr if the
  // storage has no C++ element type here or memory runs out.
  template <class T>
  inline MatrixBaseT<T> * newStoredMatrix( const StorageDescriptor * d, const DimType &dim, Index longest = 0 ) {
    using Number = typename T::Number;
    const String cxx( d->cxxStorage );
    MatrixBaseT<T> * m = nullptr;
    #if GGGAX_ENABLE
    if ( d->text )                   m = new TextMatrixT<T>( dim, longest );
    else
    #endif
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

  // What one scalar of a storage takes in memory.
  template <typename Number>
  inline size_t storageScalarBytes( const StorageDescriptor * d ) {
    if ( d->text ) return sizeof( String );
    if ( d->index == 0 ) return sizeof( Number );
    return String( d->cxxStorage ).find( "16" ) != String::npos ? 2 : 1;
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
    Index longest = 0;                      // the 16 of T"Text(16)"
    bool badStorage = false;
    std::vector<typename T::Number> values; // V: written from cell 0 after the reshape
    std::vector<String> texts;              // ...and the text among it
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

    void hookDone() override { freeAll( selectName, newName, dims, values, texts ); reserved.clear(); }
    void hookCommand() override {
      byName = false; selectName.clear(); selectIndex = -1;
      newName.clear(); hasNewName = false; dims.clear();
      storage = nullptr; longest = 0; badStorage = false; okay = 1;
      values.clear(); texts.clear(); repeat = false;
    }

    void hookCode() override {
      if ( code == Size ) dims.clear();
    }

    void hookNumber() override {
      switch ( code ) {
        case Register: byName = false; selectIndex = refIndex( number ); break;
        case Size: {
          // Whole numbers of at least 1, as in TS.
          const Index d = argIndex( number );
          dims.push_back( d < 1 ? 1 : d );
          break;
        }
        case Storage:
          storage = storageByIndex( refIndex( number ) );
          longest = 0;
          badStorage = !storage;
          break;
        // V is held until the end, so its place on the line doesn't matter.
        case Value: values.push_back( number ); break;
        case Repeat: repeat = number != Number( 0 ); break;
        default: break;
      }
    }

    void hookString() override {
      if ( code == Register ) { byName = true; selectName = string; }
      else if ( code == Alias ) { newName = string; hasNewName = true; }
      else if ( code == Storage ) { storage = storageByName( string, longest ); badStorage = !storage; }
      else if ( code == Value ) texts.push_back( string );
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

      // A matrix of numbers takes the numbers in V and passes over the text; one
      // of text takes nothing else.
      const bool isText = storage ? storage->text : reg && reg->holdsText();
      const Index count = (Index) ( isText ? texts.size() : values.size() );

      // With no S, a new buffer is as long as its V.
      if ( !reg && dims.empty() && count ) dims.push_back( count );

      if ( reg && isText != reg->holdsText() ) {
        machine->outputFail( (Int) GGGFail::LimitExceeded, "text and numbers don't convert" );
        return;
      }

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

      // Text is checked before anything changes: `more` is the bytes V will write.
      size_t more = 0;
      if ( isText && !textFits( reg, size, more ) ) return;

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
        if ( !reserve( size, storageScalarBytes<Number>( kind ), finalName, 0, more ) ) return;
        MatrixBaseT<T> * m = newStoredMatrix<T>( kind, dim, longest );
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
        const bool sameStorage = !storage || ( currentStorage && ( isText ? reg->longestText() == longest : String( currentStorage ) == storage->name ) );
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
          const size_t scalar = sameStorage ? (size_t) reg->scalarSize : storageScalarBytes<Number>( storage );
          if ( !reserve( resizes ? size : 0, scalar, hasNewName ? newName : reg->name, reg->textBytes(), more ) ) return;
        } else if ( more && !machine->memory.fits( MemoryPool::Matrix, more ) ) {
          machine->outputFail( (Int) GGGFail::LimitExceeded, TextFails::OutOfMemory );
          return;
        }
        const size_t held = reg->textBytes();
        if ( resizes || renames ) reg->keepHostState();
        if ( sameStorage && !sameDim ) {
          if ( !reg->reshape( dim ) ) {
            machine->outputFail( (Int) GGGFail::LimitExceeded, "buffer cannot be reshaped" );
            return;
          }
          reg->charge.swap( reserved );
          reg->charge.giveBack( held - reg->textBytes() );
        } else if ( !sameStorage ) {
          if ( !reg->machineCreated ) {
            machine->outputFail( (Int) GGGFail::LimitExceeded, "buffer cannot change storage" );
            return;
          }
          MatrixBaseT<T> * m = newStoredMatrix<T>( storage, dim, longest );
          if ( !m ) {
            machine->outputFail( (Int) GGGFail::LimitExceeded, "buffer too large" );
            return;
          }
          DimCopyCells( reg->dim, dim, [&]( Index from, Index to ) {
            // A buffer made with no size has no first cell to move.
            if ( !isText ) m->writeScalarFloat( reg->readScalarFloat( from, 0 ), to );
            else if ( const String * text = reg->readText( from ) ) m->writeText( *text, to );
          } );
          m->name = reg->name;
          m->watchRank = reg->watchRank;
          m->charge.swap( reserved );
          m->charge.giveBack( held - m->textBytes() );
          machine->replaceMade( reg, m );
          reg = m;
        }
      }

      if ( hasNewName && reg->name != newName ) registers->setItemName( reg, newName );

      // The same write as `G20 R<buffer> V...` (G1 to tile), after the
      // reshape: from cell 0 in flat order, which is G20's walk from P0.
      if ( count ) {
        const Index cells = reg->sizeScalar();
        for ( Index i = 0; i < cells && ( repeat || i < count ) && machine->work(); i++ ) {
          if ( !isText ) reg->writeScalarFloat( values[ i % count ], i );
          else if ( const char * failure = machine->writeText( reg, i, &texts[ i % count ] ) ) {
            machine->failText( failure );
            return;
          }
        }
      }
      machine->outputOK();
    }

  private:
    MemoryCharge reserved;           // for the buffer being made

    // Take a buffer's memory from the budget before making it, with the text it
    // keeps, and see that there is room for `more` text to be written. Reports
    // when there is too little.
    bool reserve( Index size, size_t scalar, const String &bufferName, size_t text, size_t more ) {
      reserved.clear();
      if ( reserved.add( machine->memory, MemoryPool::Matrix, matrixBytes( size, scalar, bufferName ) + text )
        && machine->memory.fits( MemoryPool::Matrix, more ) )
        return true;
      machine->outputFail( (Int) GGGFail::LimitExceeded, TextFails::OutOfMemory );
      return false;
    }

    // Whether V, and the text `reg` already has, may go in a matrix of text with
    // this many cells. `more` becomes the bytes V will write, tiled or once.
    bool textFits( MatrixBaseT<T> * reg, Index cells, size_t & more ) {
      if ( !values.empty() ) {
        machine->failText( TextFails::NotText );
        return false;
      }
      const Index most = storage ? longest : reg->longestText();
      bool fits = true;
      for ( const String & text : texts ) fits = fits && !( most && text.size() > (size_t) most );
      // Only a lower limit than the buffer has can be too short for what it holds.
      if ( reg && most && ( !reg->longestText() || most < reg->longestText() ) ) {
        if ( !machine->work( reg->sizeScalar() + (std::int64_t) ( reg->textBytes() >> 3 ) ) ) return false;
        for ( Index i = 0; fits && i < reg->sizeScalar(); i++ ) fits = reg->readText( i )->size() <= (size_t) most;
      }
      if ( !fits ) {
        machine->failText( TextFails::TooLong );
        return false;
      }
      const size_t count = texts.size();
      if ( !count ) return true;
      size_t whole = 0, part = 0;
      const size_t times = repeat ? (size_t) cells / count : (size_t) cells >= count;
      const size_t rest = repeat ? (size_t) cells % count : times ? 0 : (size_t) cells;
      for ( size_t i = 0; i < count; i++ ) {
        whole += texts[i].size();
        if ( i < rest ) part += texts[i].size();
      }
      more = times * whole + part;
      return true;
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
