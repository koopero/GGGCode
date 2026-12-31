#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <type_traits>
#include "./Types.h"
#include "./Dim.h"
#include "./List.h"
#include "./Regions.h"
#include "./Memory.h"
#include "./gen/Storage.h"

namespace ggg {

  // Type-erased, non-template base shared by every matrix. This is the handle
  // the register table / command layer holds (it can read/write any matrix as
  // the configured Number without knowing its Storage type), and the seam that grizzlar's
  // buffers plug into (directly, once the header merge lands; via an adapter
  // until then). It is a ListItem so it can live in a List<MatrixBase> register
  // table, addressed by index (R) or name (L).
  template <class T = DefaultTraits>
  class MatrixBaseT : public ListItem {
  public:
    using Number = typename T::Number;

    DimType dim;
    Index size = 0;           // total scalar count
    Index scalarSize = 0;     // bytes per scalar element
    uint32_t changeIndex = 0; // bumped on every mutation; drives watch/dirty

    virtual ~MatrixBaseT() {}

    void setChanged() { changeIndex++; }

    // G25 watch state. Once a G25 has looked at this matrix, `watched` is set
    // and every scalar write that changes a value adds its cell to `dirty`
    // (sorted, disjoint flat runs), which the next G25 reports and clears.
    // `watchSpec` is the header (index/name/dim) last reported, so a change of
    // shape or name restates it. Unwatched matrices pay one bool test a write.
    bool watched = false;
    Regions dirty;
    String watchSpec;
    size_t watchRank = 0;            // axes that header had

    void markDirty( Index index ) { RegionsAdd( dirty, Region{ index, index + 1 } ); }

    // The storage name a G30 header gives (ggggx.storage), or nullptr when
    // this matrix's storage has no wire name (a host's own element type).
    virtual const char* storageName() const { return nullptr; }

    // Set on matrices G30 created. The machine owns those outright, so G30 may
    // replace one with a matrix of another storage; a host's matrix is only
    // ever reshaped in place.
    bool machineCreated = false;

    // Bytes this matrix has reserved from the machine's memory budget: none for
    // a host's own matrix until a program resizes it.
    MemoryCharge charge;
    MemoryCharge watchCharge;

    // How a host's matrix was before a program first changed its name or shape,
    // for Machine::reset() to put back.
    bool changedByProgram = false;
    String hostName;
    DimType hostDim;
    void keepHostState() {
      if ( machineCreated || changedByProgram ) return;
      changedByProgram = true;
      hostName = this->name;
      hostDim = dim;
    }

    // Set by the host to fix this matrix's shape and storage for good: G30 may
    // still rename it, but any change of size or storage fails, and reshape()
    // refuses. For memory the host has laid out (an LED strip, a frame buffer).
    bool locked = false;

    // Change the shape in place, keeping each cell whose coordinate is inside
    // both shapes and zeroing the rest. False when this matrix cannot: its
    // memory belongs to the host.
    virtual bool reshape( const DimType & newDim ) { return false; }

    // Free memory the matrix allocated itself, before it is deleted.
    virtual void release() {}

    Index sizeScalar() const { return size; }
    Index sizeBytes() const { return size * scalarSize; }
    Index components() const { return dim.size() > 0 ? dim[0] : 1; }
    Index sizeVec() const { Index c = components(); return c ? size / c : size; }

    // Type-erased scalar access through the configured language Number.
    // Concrete Matrix overrides these against its typed storage. The historical
    // method names remain for source compatibility.
    virtual Number readScalarFloat( Index index, Number defaultValue = 0 ) const { return defaultValue; }
    // Read-or-fail: false when the index is out of range (or there is no
    // storage), rather than signalling it with an out-of-band value. Callers
    // that need to tell "absent" from "read a 0" use this one.
    virtual bool readScalarChecked( Index index, Number &out ) const { return false; }
    virtual void writeScalarFloat( Number value, Index index ) {}
    virtual bool allocate() { return false; }

    // A matrix of text (TextMatrixT below) answers these, and its cells can't be
    // read or written as numbers. All of them do nothing for one of numbers.
    // Without GGGAX_ENABLE they are constants, so that the compiler can drop
    // whatever they guard.
    #if GGGAX_ENABLE
    virtual bool holdsText() const { return false; }
    // The text in a cell; nullptr outside the matrix.
    virtual const String * readText( Index index ) const { return nullptr; }
    // Put text in a cell. False when the cell isn't there or the text is longer
    // than longestText() allows.
    virtual bool writeText( const String &text, Index index ) { return false; }
    // The most bytes one cell may hold, 0 for any number, and what all the cells
    // hold together.
    virtual Index longestText() const { return 0; }
    virtual size_t textBytes() const { return 0; }
    #else
    static constexpr bool holdsText() { return false; }
    static constexpr const String * readText( Index ) { return nullptr; }
    static constexpr bool writeText( const String &, Index ) { return false; }
    static constexpr Index longestText() { return 0; }
    static constexpr size_t textBytes() { return 0; }
    #endif

    // --- Type-erased convenience layer -------------------------------------
    // These let a caller read/write any matrix through the base handle without
    // knowing its Storage, routing through the virtual scalar accessors. They
    // are the seam grizzlar's hardware-abstraction layer plugs into (it holds a
    // MatrixBase& and reads/writes cells as scalars or component-vectors). The
    // concrete Matrix redeclares the same names against its typed storage, so a
    // call on a concrete object takes the fast, non-virtual path; a call through
    // MatrixBase& takes this one.

    template <typename RT>
    RT readScalar( Index index, RT value = RT() ) const {
      return (RT) readScalarFloat( index, (Number) value );
    }

    template <typename WT>
    void writeScalar( WT value, Index index = 0 ) {
      writeScalarFloat( (Number) value, index );
    }

    // Read/write a cell's components. Two overload families, selected by return-
    // type SFINAE: a VECTOR form for a caller-supplied vecN (duck-typed on
    // V::num_of_components + operator[]), and a SCALAR form for a single
    // arithmetic component. `...IndexVec` addresses the cell's first component
    // directly (scalar base); the `...Vec` forms multiply a cell index by the
    // component count (dim[0]). Return-type SFINAE (not a defaulted template
    // param) keeps the two families from colliding as redeclarations.

    template <typename V>
    auto readIndexVec( Index scalarIndex, V value = V() ) const
      -> decltype( (void) V::num_of_components, V() ) {
      const Index n = components();
      for ( int c = 0; c < (int) V::num_of_components && c < (int) n; c++ ) {
        Index i = scalarIndex + c;
        if ( i < 0 || i >= size ) break;
        value[c] = (float) readScalarFloat( i, 0 );
      }
      return value;
    }
    template <typename S>
    auto readIndexVec( Index scalarIndex, S value = S( 0 ) ) const
      -> typename std::enable_if< std::is_arithmetic<S>::value, S >::type {
      return readScalar<S>( scalarIndex, value );
    }

    template <typename V>
    auto writeIndexVec( const V & value, Index scalarIndex = 0 )
      -> decltype( (void) V::num_of_components, Index() ) {
      const Index n = components();
      Index wrote = 0;
      for ( int c = 0; c < (int) V::num_of_components && c < (int) n; c++ ) {
        Index i = scalarIndex + c;
        if ( i < 0 || i >= size ) break;
        writeScalarFloat( (Number)(float) value[c], i );
        wrote++;
      }
      return wrote;
    }
    template <typename S>
    auto writeIndexVec( S value, Index scalarIndex = 0 )
      -> typename std::enable_if< std::is_arithmetic<S>::value, Index >::type {
      writeScalar<S>( value, scalarIndex );
      return 1;
    }

    template <typename V>
    auto readVec( Index cellIndex = 0, V value = V() ) const
      -> decltype( (void) V::num_of_components, V() ) {
      return readIndexVec<V>( cellIndex * components(), value );
    }
    template <typename S>
    auto readVec( Index cellIndex = 0, S value = S( 0 ) ) const
      -> typename std::enable_if< std::is_arithmetic<S>::value, S >::type {
      return readScalar<S>( cellIndex * components(), value );
    }

    template <typename V>
    auto writeVec( const V & value, Index cellIndex = 0 )
      -> decltype( (void) V::num_of_components, Index() ) {
      return writeIndexVec<V>( value, cellIndex * components() );
    }
    template <typename S>
    auto writeVec( S value, Index cellIndex = 0 )
      -> typename std::enable_if< std::is_arithmetic<S>::value, Index >::type {
      writeScalar<S>( value, cellIndex * components() );
      return 1;
    }
  };
  using MatrixBase = MatrixBaseT<>;

  template <typename Storage, bool Watch, class T = DefaultTraits>
  class Matrix : public MatrixBaseT<T> {
    using Base = MatrixBaseT<T>;
  public :
    using Number = typename T::Number;
    // The dependent base's members are not visible unqualified without these.
    using Base::dim;
    using Base::size;
    using Base::scalarSize;
    using Base::setChanged;

    Storage * data = nullptr;
    bool owned = false;              // data came from allocate() or reshape()

    // Free memory this matrix allocated itself. Not done by a destructor: a
    // host may copy a Matrix by value, and the copies would free it twice.
    void release() override {
      if ( owned ) free( data );
      data = nullptr;
      owned = false;
    }

    Matrix( DimType _dim, Storage * _data = nullptr ) {
      dim = _dim;
      size = DimSize( dim );
      scalarSize = sizeof( Storage );
      data = _data;
    }

    bool allocate( Storage * setPtr ) {
      if ( data ) {
        return false;
      } else {
        data = setPtr;
        return true;
      }
    }

    bool allocate() override {
      if ( !data) {
        data = (Storage*) calloc( size > 0 ? size : 1, sizeof( Storage ) );
        owned = !!data;
        return !!data;
      } else {
        return true;
      }
    }

    // Alias this matrix's storage into an external buffer at an offset, rather
    // than owning an allocation. Used when another system owns the memory (e.g.
    // grizzlar's LED strip aliasing a FastLED CRGB array). Unlike allocate(ptr)
    // it does not guard on existing data -- it re-points unconditionally.
    // Templated on the source pointer type so a caller can alias a raw byte
    // buffer into a matrix of any Storage (the offset is in source-element
    // units, matching the pre-merge void* behaviour).
    template <typename P>
    void mapTo( P * base, Index offset = 0 ) {
      data = reinterpret_cast<Storage *>( &base[offset] );
    }

    // Type-erased overrides (MatrixBase) -- used by the register/command layer.
    Number readScalarFloat( Index index, Number defaultValue = 0 ) const override {
      if ( index < 0 || index >= size || !data ) return defaultValue;
      return (Number) data[index];
    }

    bool readScalarChecked( Index index, Number &out ) const override {
      if ( index < 0 || index >= size || !data ) return false;
      out = (Number) data[index];
      return true;
    }

    // The machine's own Number (or a float type) is the "Array" storage.
    const char* storageName() const override {
      return ( std::is_same<Storage, Number>::value || std::is_floating_point<Storage>::value )
        ? StorageDescriptors[0].name : nullptr;
    }

    bool reshape( const DimType & newDim ) override {
      if ( this->locked || ( data && !owned ) ) return false;
      const Index newSize = DimSize( newDim );
      Storage * next = (Storage*) calloc( newSize > 0 ? newSize : 1, sizeof( Storage ) );
      if ( !next ) return false;
      if ( data ) {
        DimCopyCells( dim, newDim, [&]( Index from, Index to ) { next[to] = data[from]; } );
        free( data );
      }
      data = next;
      owned = true;
      dim = newDim;
      size = newSize;
      setChanged();
      return true;
    }

    void writeScalarFloat( Number value, Index index ) override {
      if ( index < 0 || index >= size || !data ) return;
      Storage next = value;
      if ( Watch || this->watched ) {
        if ( !( data[index] == next ) ) {
          if ( Watch ) setChanged();
          if ( this->watched ) this->markDirty( index );
        }
      }
      data[index] = next;
    }

    // Typed writes report to a G25 watch the same way, cell by cell.
    template <typename Write>
    void storeWatched( Index ind, const Write & value ) {
      if ( this->watched ) {
        Storage next = value;
        if ( !( data[ind] == next ) ) this->markDirty( ind );
        data[ind] = next;
      } else {
        data[ind] = value;
      }
    }

    Index index( const Index & _index ) {
      return _index;
    }

    Index index( const DimType &_dim ) {
      return DimIndex( dim, _dim );
    }

    Index index( const std::initializer_list<int> & index ) {
      return DimIndex( dim, index );
    }

    template <typename Lookup>
    Number readNumber( const Lookup &coord, Number defaultValue = 0 ) {
      return readNumber( index(coord), defaultValue );
    }

    Number readNumber( const Index & index, Number defaultValue = 0 ) {
      if ( index < 0 || index >= size ) return defaultValue;
      return data[index];
    }

    Number readNumber( const DimType & coord, Number defaultValue = 0 ) {
      return readNumber( index(coord), defaultValue );
    }

    template <typename Read>
    Index read( const Index & index, Read * dest, Index count ) {
      Index result = 0;
      for ( Index k = 0; k < count && ( index + k ) < size; k++ ) {
        dest[k] = data[index + k];
        result++;
      }
      return result;
    }

    template <typename Lookup, typename Read>
    Index read( const Lookup &coord, Read * dest, Index count ) {
      return read( index(coord), dest, count );
    }

    template <typename Write>
    Index write( const Write & value, const Index & ind = 0 ) {
      if ( ind < 0 || ind >= size ) return 0;
      storeWatched( ind, value );
      if ( Watch ) setChanged();
      return 1;
    }

    template <typename Write>
    Index write( Write value, const DimType & coord ) {
      return write( value, index(coord) );
    }

    template <typename Write>
    Index write(std::initializer_list<Write> values, Index ind = 0 ) {
      Index wrote = 0;
      for ( Write value : values ) {
        if ( ind < 0 || ind >= size ) break;
        storeWatched( ind, value );
        wrote++;
        ind++;
      }
      if ( Watch && wrote ) setChanged();
      return wrote;
    };

    template <typename Write>
    Index write( std::initializer_list<Write> values, const DimType & coord ) {
      return write( values, index(coord) );
    }


    template <typename Write>
    Index write( const Write * source, const Index &count, const Index & index = 0 ) {
      Index last = index + count;
      Index result = 0;

      for ( Index i = index; i < last && i < size; i++ ) {
        storeWatched( i, source[i - index] );
        result++;
      }
      if ( Watch && result ) setChanged();
      return result;
    }

    // The component-vector / scalar accessors (readIndexVec / writeIndexVec /
    // readVec / writeVec) live on MatrixBaseT and are inherited here; they route
    // through the virtual scalar accessors above. (A typed, non-virtual fast
    // path could be added here later if the shader inner loop needs it.)
  };

  // Why a value a program gives can't go in a matrix of text (TextFails in
  // ts/ggg/Machine.ts).
  namespace TextFails {
    inline constexpr char NotText[] = "not text";
    inline constexpr char TooLong[] = "text too long";
    inline constexpr char OutOfMemory[] = "out of memory";
  }

  #if GGGAX_ENABLE
  // A matrix whose cells are text of any length, or of at most `longest` bytes
  // of UTF-8 (T"Text" and T"Text(16)").
  template <class T = DefaultTraits>
  class TextMatrixT : public MatrixBaseT<T> {
    using Base = MatrixBaseT<T>;
    std::vector<String> cells;       // at least one, until release()
    Index longest;
    size_t bytes = 0;
    String label;
  public:
    using Number = typename T::Number;
    using Base::dim; using Base::size; using Base::scalarSize;

    explicit TextMatrixT( DimType _dim, Index _longest = 0 ) : longest( _longest > 0 ? _longest : 0 ), label( "Text" ) {
      dim = _dim;
      size = DimSize( dim );
      scalarSize = sizeof( String );
      if ( longest ) label += "(" + std::to_string( (long) longest ) + ")";
      cells.resize( size > 0 ? size : 1 );
    }

    const char* storageName() const override { return label.c_str(); }
    bool holdsText() const override { return true; }
    Index longestText() const override { return longest; }
    size_t textBytes() const override { return bytes; }

    bool allocate() override { return !cells.empty(); }
    void release() override { std::vector<String>().swap( cells ); bytes = 0; }

    bool reshape( const DimType & newDim ) override {
      if ( this->locked ) return false;
      const Index newSize = DimSize( newDim );
      std::vector<String> next( newSize > 0 ? newSize : 1 );
      bytes = 0;
      if ( !cells.empty() ) DimCopyCells( dim, newDim, [&]( Index from, Index to ) {
        bytes += cells[from].size();
        next[to].swap( cells[from] );
      } );
      cells.swap( next );
      dim = newDim;
      size = newSize;
      this->setChanged();
      return true;
    }

    const String * readText( Index index ) const override {
      return index >= 0 && index < size && !cells.empty() ? &cells[index] : nullptr;
    }

    bool writeText( const String &text, Index index ) override {
      if ( index < 0 || index >= size || cells.empty() ) return false;
      if ( longest && text.size() > (size_t) longest ) return false;
      if ( cells[index] == text ) return true;
      bytes += text.size() - cells[index].size();
      // A new string, so that a shorter text gives the longer one's memory back.
      String( text ).swap( cells[index] );
      if ( this->watched ) this->markDirty( index );
      return true;
    }
  };
  using TextMatrix = TextMatrixT<>;
  #endif

  // Backwards-compatible alias: MatrixStatic was the pre-merge name.
  template <typename Storage, bool Watch, class T = DefaultTraits>
  using MatrixStatic = Matrix<Storage, Watch, T>;

}; // namespace ggg
