#pragma once

#include "./Types.h"
#include <cmath>
#include "./autogen.h"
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
}; // namespace ggg
