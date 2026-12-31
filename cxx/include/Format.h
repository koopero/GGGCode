#pragma once

#include "./Types.h"
#include <cmath>
#include "./autogen.h"
#include "./gen/GXRuntimeEnums.h"
#include "./ggg/NumberOps.h"

namespace ggg {
  // A quoted string argument, escaped as the TS formatter does (JSON).
  inline String FormatString( const String &value ) {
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

  // N is deduced from the argument, so call sites are unchanged.
  template <typename N>
  inline String FormatNumber( const N &number ) {
    return NumberOps<N>::format( number );
  }

  // With `decimals` digits after the point; below 0, however many it has.
  template <typename N>
  inline String FormatNumber( const N &number, int decimals ) {
    return decimals < 0 ? NumberOps<N>::format( number ) : NumberOps<N>::format( number, decimals );
  }

  // The character of a UTF-8 text at byte `at`: its code point, and the bytes it
  // takes. A byte that isn't part of a whole character is one by itself, so no
  // byte stops the rest from being read.
  inline size_t readCharacter( const String &text, size_t at, unsigned &point ) {
    const uint8_t lead = (uint8_t) text[at];
    point = lead;
    const size_t extra = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
    unsigned bits = lead & ( extra == 3 ? 0x07 : extra == 2 ? 0x0F : 0x1F );
    for ( size_t k = 1; k <= extra; k++ ) {
      if ( at + k >= text.size() || ( (uint8_t) text[at + k] & 0xC0 ) != 0x80 ) return 1;
      bits = ( bits << 6 ) | ( (uint8_t) text[at + k] & 0x3F );
    }
    if ( extra ) point = bits;
    return extra + 1;
  }

  // The encoding an E argument asks for (ggggx.encoding), by index or name: the
  // letter after a hex list's 0, or 0 for decimal, which is also what anything
  // unknown gives.
  inline Char hexEncodingLetter( Int index ) {
    const char *name = ggggxRuntimeEnumName( EnumGroupIndex::Encoding, index );
    return name && name[0] == '0' ? name[1] : 0;
  }
  inline Char hexEncodingLetter( const String &name ) {
    if ( name.size() == 2 && name[0] == '0' ) switch ( name[1] ) {
      case HexEncodings::HexNorm2: case HexEncodings::HexNorm1:
      case HexEncodings::HexList2: case HexEncodings::HexList1:
        return name[1];
      default: break;
    }
    // A name that is all digits is an index, as for every other enum in TS.
    if ( name.empty() || name.find_first_not_of( "0123456789" ) != String::npos ) return 0;
    return hexEncodingLetter( toInteger<Int>( std::strtod( name.c_str(), nullptr ) ) );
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
}; // namespace ggg
