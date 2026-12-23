import { GGG, CasedString, Primitive, RangeAxis, Reference, ParseOptions, UnitaryNames, UnitaryValues, HexEncodings } from "./Language"
import { HexModifiers, HexModifier } from "./hexlist"


const hexPrefixCodes = HexEncodings.HexList1 + HexEncodings.HexList2 + HexEncodings.HexNorm1 + HexEncodings.HexNorm2 + HexEncodings.HexNumber
// A leading sign negates every value the hex token carries ("-0I5A" is -5,-10).
// Without it the sign fell to the decimal match, which read "-0" and left the
// prefix letter to start a new argument ("V-0X1F" became V0 then X1 and F).
const hexNumberPattern = `^([+-]?)0[${hexPrefixCodes}][0-9a-f]+`
const hexNumber = new RegExp( hexNumberPattern, "i" )
// The `\.\d+` alternative accepts a leading decimal point (".5" is 0.5). Without
// it a number had to start with a digit, so ".5" matched nothing at all and was
// dropped -- silently, even mid-list ("V1,.5" yielded just 1).
// A point with nothing after it belongs to the number too: "2." is 2.
const decimalNumber = /^[+-]?(\d+(\.\d*)?|\.\d+)([Ee][+-]?\d+)?/
const doubleQuotedString = /^"((?:[^"\\]|\\.)*)"/

const stringEscapes = { b: "\b", f: "\f", n: "\n", r: "\r", t: "\t" }

// The JSON escapes of a quoted string. A backslash before anything else stands
// for itself. Mirrored by unescapeString in cxx/include/Machine.h.
function unescapeString( text:string ) {
  return text.replace( /\\(?:u([0-9a-f]{4})|([^]))/gi, ( all, hex, char ) => {
    if ( hex ) return String.fromCharCode( parseInt( hex, 16 ) )
    if ( char === "\"" || char === "\\" || char === "/" ) return char
    return stringEscapes[ char ] ?? all
  } ).replace( /[\uD800-\uDBFF](?![\uDC00-\uDFFF])|(?<![\uD800-\uDBFF])[\uDC00-\uDFFF]/g, "\uFFFD" )
}

const isSeparator = ( char:string ) =>
  char == GGG.Range || char == GGG.Uninclusive || char == "<" ||
  char == GGG.Multiplier || char == GGG.Count || char == GGG.NextAxis

const RegexEscape = ( str:string ) => str.replace( /[-/\\^$*+?.()|[\]{}]/g, "\\$&" )
const referenceReg = new RegExp( `^${RegexEscape(GGG.Reference)}([a-zA-Z0-9_]*)(${RegexEscape(GGG.At)}?)(${RegexEscape(GGG.Subscript)}?)` )

// A leading sign negates the constant: "-π" is -3.14159. Captured separately so
// the sign can be applied to the looked-up value.
const unitaryPattern = new RegExp( `^([+-]?)([${Object.values(UnitaryNames).map(RegexEscape).join("")}])`, "iu" )
// A sign directly before a non-ASCII character negates its code point too.
const signedUnicode = /^([+-])(.)/u
// "0X" with no hex digits after it is not a number; consume it and yield nothing
// rather than falling through to the decimal match and producing a bare 0.
const hexPrefixEmpty = new RegExp( `^[+-]?0[${hexPrefixCodes}]`, "i" )
const unitaryMap: Record<string, number> = {}
for ( const [name, value] of Object.entries(UnitaryValues) ) {
  unitaryMap[name] = value
  if ( name !== name.toUpperCase() ) unitaryMap[name.toUpperCase()] = value
  if ( name !== name.toLowerCase() ) unitaryMap[name.toLowerCase()] = value
}

const hexDigitReg = /[0-9a-fA-F]/g

// A negated value is pushed with no encoding: the hex formats cannot write a
// sign, so it formats back out as a plain decimal.
function parseHexList( str:string, hexConfig:HexModifier, negative:boolean, pushNumber:( num:number, encoding:string, finish:boolean ) => void ) : void {
  const { digits, div } = hexConfig
  const encoding = negative ? "" : hexConfig.encoding

  let accum = ""
  let count = 0
  str.replace( hexDigitReg, ( v ) => {
    accum += v
    count += 1
    if ( count == digits ) {
      const value = parseInt( accum, 16 ) / div
      pushNumber( negative ? -value : value, encoding, true )
      accum = ""
      count = 0
    }
    return ""
  })
}


enum AxisSymbol {
  Start = "start",
  End = "end",
  Step = "step",
  Multiplier = "multiplier",
}
const { Start, End, Step, Multiplier } = AxisSymbol

// A reference fills a number slot ($m[0|$x], $r[$i:2], V0:$n), so a slot holds
// either a number or a Reference. Only a NaN number is blank: isNaN()
// alone would call every Reference blank too.
const isReferenceSlot = ( v ) => !!v && typeof v === "object" && "register" in v
const isBlankSlot = ( v ) => typeof v === "number" && isNaN( v )

function parseExpression( numbers, symbols, encodings, keepEncoding ) {
  if ( numbers.length == 1 && symbols.length < 2 ) {
    // A lone reference is the reference itself, never wrapped in an encoding.
    if ( isReferenceSlot( numbers[0] ) ) {
      return numbers[0]
    }
    // Just a plain old number
    if ( keepEncoding ) {
      return { value: numbers[0], encoding: encodings[0] }
    } else {
      return numbers[0]
    }
  }

  let axis
  let axisIndex
  const axes: RangeAxis[] = []
  let lastSymbol
  // The range symbol that left this axis's end blank ("0:|1", ":|1"), if any:
  // such an axis is OPEN, like one with a trailing range symbol ("1|0:").
  let blankEndSymbol: string | undefined

  const isRangeSymbol = ( symbol ) => symbol == GGG.Range || symbol == GGG.Uninclusive || symbol == "<"

  function pushAxis() {
    if ( blankEndSymbol && isBlankSlot( axis.end ) ) {
      axis.open = true
      axis.inclusive = blankEndSymbol == GGG.Range
    }
    axes.push( axis )
  }

  function resetAxis() {
    axis = {
      start: NaN,
      end: NaN,
      step: NaN,
      count: NaN,
      multiplier: NaN,
      inclusive: false,
    }
    axisIndex = 0
    blankEndSymbol = undefined
  }

  resetAxis()

  for ( let i = 0; i < numbers.length; i++ ) {
    const number = numbers[i]
    const symbolBefore = symbols[i]

    // if ( !symbolBefore ) {
    //   // No symbol, just a number
    //   if ( axisIndex ) {
    //     axis[ axisIndex ] = number
    //   }
    // } else if ( symbolBefore == GGG.NextAxis ) {
    //   axes.push( axis )
    //   resetAxis()
    // } else if ( symbolBefore == ">" || symbolBefore == "<" ) {
    //   // Inclusive or exclusive
    //   if ( axisIndex == Start ) {
    //     axis.inclusive = symbolBefore == ">"
    //   } else {
    //     axisIndex = Step
    //     axis.step = number
    //   }

    // }

    if ( symbolBefore == GGG.NextAxis ) {
      if ( axis ) {
        pushAxis()
        resetAxis()
      }
    }
    if ( encodings[i] === UnitaryNames.NotANumber ) axis.notANumber = true

    // The first number of an axis is the start; every later number is routed by
    // the symbol that PRECEDES it, not by position -- so components may be
    // skipped (e.g. "a*m" sets the multiplier with no range, "a/n" a bare count).
    if ( axisIndex == 0 ) {
      axis.start = number
      axisIndex = 1
      // A blank start after a range symbol is a leading ":" ("$m[:|1]").
      if ( isBlankSlot( number ) && isRangeSymbol( symbolBefore ) ) {
        blankEndSymbol = symbolBefore
      }
    } else {
      switch ( symbolBefore ) {
        case ":":             // fills the next empty slot: end -> step -> multiplier
        case ">":             // ( a:b:s:m ); ":" ends inclusively, ">"/"<" exclusively
        case "<":
          if ( isBlankSlot( axis.end ) ) {
            axis.end = number
            axis.inclusive = symbolBefore == ":"
            if ( isBlankSlot( number ) ) {
              blankEndSymbol = symbolBefore
            }
          } else if ( isBlankSlot( axis.step ) ) {
            axis.step = number
          } else {
            axis.multiplier = number
          }
          break
        case "/":             // count
          axis.count = number
          break
        case "*":             // multiplier
          axis.multiplier = number
          break
      }
    }


  }

  // A trailing range symbol with no end value is an OPEN range ("1:", "1>"): it
  // runs to the dimension it is resolved against. Mark it so Solve can tell it
  // apart from a lone axis value, which otherwise parses identically (both end
  // up with a blank end, and "inclusive" defaults to false).
  const trailingSymbol = symbols[numbers.length]
  if ( trailingSymbol == GGG.Range ) {
    axis.open = true
    axis.inclusive = true
  } else if ( isRangeSymbol( trailingSymbol ) ) {
    axis.open = true
    axis.inclusive = false
  }

  if ( axis ) {
    pushAxis()
  }

  if ( axes.length == 1 ) {
    return axes[0]
  } else if ( axes.length > 1 ) {
    return { axes }
  }
}


export default function ParseData( str:string, options:ParseOptions = {} ) : [ Primitive[], string ] {
  const { keepEncoding = false } = options
  let numbers:( number | Reference )[] = []
  let encodings:string[] = []
  let symbols:string[] = []

  const data : Primitive[] = []
  // Each open subscript keeps its own expression: the enclosing one's pending
  // numbers/symbols are set aside in buffersStack until its `]`, so the inner
  // subscript neither reads nor finishes them.
  const subscriptStack:any[] = []
  const buffersStack:{ numbers:any[], encodings:string[], symbols:string[] }[] = []
  let currentList = data


  function pushNumber( value:number|Reference, encoding: string, finish:boolean ) {
    // A value with no separator recorded before it starts a new expression. The
    // token loop already finishes one when a non-separator follows a value; a
    // subscript's `]` is the one place a value can end with nothing finished
    // ($r[0]5, $r[0]$r).
    if ( numbers.length && symbols.length <= numbers.length ) {
      finishExpression()
    }
    numbers.push( value )
    encodings.push( encoding )
    if ( !symbols.length ) {
      symbols.push( "" )
    }

    if ( finish ) {
      finishExpression()
    }
  }

  function finishExpression() {
    if ( numbers.length || symbols.length ) {
      const item = parseExpression( numbers, symbols, encodings, keepEncoding )
      currentList.push( item )
    }

    numbers = []
    encodings = []
    symbols = []
  }

  function pushSymbol( value:string ) {
    symbols.push( value )
  }

  function pushString( value:string, encoding: string ) {
    // What came before it is a value of its own, and comes first.
    finishExpression()
    if ( keepEncoding ) {
      currentList.push( { value, encoding } )
    } else {
      currentList.push( value )
    }
  }

  // True from a subscript's `]` until the next token, which is the only place
  // a `]` or `,` can arrive with nothing matched before it.
  let afterSubscript = false

  function closeSubscript() {
    finishExpression()
    subscriptStack.pop()
    const saved = buffersStack.pop()
    if ( saved ) {
      ( { numbers, encodings, symbols } = saved )
    }
    if ( subscriptStack.length ) {
      currentList = subscriptStack[subscriptStack.length-1].subscript
    } else {
      currentList = data
    }
    afterSubscript = true
  }

  // End a value that a `]` left unfinished, for a token that may push none of
  // its own: "$r[0]0X:2" is the cell then 0X, as "$r0X:2" is the buffer then 0X.
  function endSubscripted() {
    if ( afterSubscript && symbols.length <= numbers.length ) finishExpression()
  }

  while( str ) {
    // Whitespace other than a space is ignored inside the value stream, as in
    // the C++ parser: "V1,\t2" is 1,2 (a tab ended the value, the next
    // separator or digit continues the list). A space still ends the argument
    // -- it is EndArgument in the output format too.
    while ( str && ( str[0] == "\t" || str[0] == "\r" || str[0] == "\v" || str[0] == "\f" ) ) {
      // A `]` leaves its reference unfinished, so the tab ends it: "$r[]\t:2" is
      // the buffer then 0 to 2.
      endSubscripted()
      afterSubscript = false
      str = str.substring( 1 )
    }
    if ( !str ) break

    let match:RegExpMatchArray|null = null
    let opened = false                 // this token opened a subscript

    const unicode = (str.match( /^./u ) || [""])[0].codePointAt(0) || 0

    if ( ( match = str.match( unitaryPattern ) ) ) {
      const value = unitaryMap[ match[2] ]
      const encoding = match[2] === UnitaryNames.NotANumber ? match[2] : GGG.EncodedOne
      pushNumber( match[1] === "-" ? -value : value, encoding, false )
    } else if ( unicode >= 0x80 ) {
      // Unicode character as number
      const uniChar = String.fromCodePoint( unicode )
      pushNumber( unicode, uniChar, false )
      match = [ uniChar ]
    } else if ( ( match = str.match( signedUnicode ) ) && ( match[2].codePointAt(0) || 0 ) >= 0x80 ) {
      // Signed code point ("-☃"). Re-read with the full code point so astral
      // characters are not split.
      const signed = str.substring(1)
      const point = ( signed.match( /^./u ) || [""] )[0]
      const cp = point.codePointAt(0) || 0
      pushNumber( match[1] === "-" ? -cp : cp, point, false )
      match = [ match[1] + point ]
    } else if ( str[0] == GGG.StringToEOL && !subscriptStack.length ) {
      // String to end of line
      let endIndex = str.indexOf( GGG.End )
      if ( endIndex == -1 ) {
        endIndex = str.length
      }
      const value = str.substring(1, endIndex)
      pushString( value, GGG.StringToEOL )
      str = str.substring( endIndex )
      break
    } else if ( ( match = str.match( referenceReg ) ) ) {
      // Is reference. Always emit the reference; a bare $name (no subscript)
      // reads the whole register at solve time. With a subscript, descend so
      // the bracketed expression becomes reference.subscript. An `@` before the
      // subscript marks an offset reference: it yields the flat offsets computed
      // from the subscript coordinates against the register, not the values.
      const register = match[1] ? match[1] : null
      const offset = match[2] === GGG.At
      const subscriptStart = match[3]
      const reference = { register, subscript: [], offset }

      // The reference is a number slot of the expression being built, so it can
      // be an axis coordinate or a range component ($m[0|$x], $r[$i[0]:2],
      // V0:$n). On its own it is just the reference.
      pushNumber( reference as Reference, "", false )

      if ( subscriptStart ) {
        opened = true
        subscriptStack.push( reference )
        buffersStack.push( { numbers, encodings, symbols } )
        numbers = []
        encodings = []
        symbols = []
        currentList = reference.subscript
      }
    } else if ( ( match = str.match( hexNumber ) ) ) {
      // Hex number
      const negative = match[1] === "-"
      const hexMatch = match[0].substring( match[1].length )
      const hexData = hexMatch.substring(2)
      const hexModCode = CasedString(hexMatch[1])
      const hexConfig = HexModifiers[ hexModCode ]

      if ( hexConfig ) {
        endSubscripted()
        parseHexList( hexData, hexConfig, negative, pushNumber )
      } else {
        const value = parseInt( hexData, 16 )
        pushNumber( negative ? -value : value, negative ? "" : HexEncodings.HexNumber, false )
      }
    } else if ( ( match = str.match( hexPrefixEmpty ) ) ) {
      // Matched but pushes no value: an empty hex prefix is not a number.
      endSubscripted()
    } else if ( ( match = str.match( decimalNumber ) ) ) {
      const value = parseFloat( match[0] )
      pushNumber( value, "", false )
    } else if ( !subscriptStack.length && ( match = str.match( doubleQuotedString ) ) ) {
      pushString( unescapeString( match[1] ), GGG.Quote )
    }

    if ( !match ) {
      const tail = str[0]
      // A `]` with no value before it closes the open subscript: straight after
      // another one closed ($a[$b[0]]) or after a trailing symbol ($r[1:]).
      if ( tail == GGG.SubscriptEnd && subscriptStack.length ) {
        str = str.substring(1)
        closeSubscript()
        continue
      }
      // A comma with no value before it carries the list on: straight after a
      // subscript closed ($r[0],7), after a trailing symbol ("1:,2"), or as an
      // empty item (",1", "1,,2"). An empty item yields nothing; it used to stop
      // the parse, silently dropping every value after it ("V1,,2" gave just 1).
      if ( tail == GGG.Comma ) {
        afterSubscript = false
        finishExpression()
        str = str.substring(1)
        continue
      }
      // A subscript just closed: its reference is the number before this
      // separator ($r[$i[0]:2], V$r[0]:5), so no blank goes in.
      if ( afterSubscript && isSeparator( tail ) ) {
        afterSubscript = false
        str = str.substring(1)
        pushSymbol( tail )
        continue
      }
      // A symbol with no number before it gets a blank number slot injected
      // ("$m[:|1]", or a leading ":" in "V:2"), so the symbol routing stays
      // aligned and the blank resolves like any omitted component (a blank
      // start counts as 0). The slot used to require a number or symbol
      // already in flight, so a symbol at the very start of a value ended the
      // parse and dropped the rest of the line ("V:2" yielded nothing).
      if ( isSeparator( tail ) ) {
        pushNumber( NaN, "", false )
        str = str.substring(1)
        pushSymbol( tail )
        continue
      }
      // A string that never closes takes the rest of the line with it. Inside a
      // subscript there are no strings, and a quote means nothing.
      if ( tail == GGG.Quote && !subscriptStack.length ) {
        str = ""
        break
      }
      // A space or a letter ends the argument, but not inside a subscript.
      if ( !subscriptStack.length && ( tail == GGG.EndArgument || /[a-z]/i.test( tail ) ) ) break
      // Anything else means nothing here and only separates values ("V1#2" is
      // 1,2), as does a sign with no value after it ("V-,2" is 2).
      afterSubscript = false
      str = str.substring(1)
      continue
    }

    afterSubscript = false
    str = str.substring( match[0].length )

    if ( !str )
      break

    const tail = str[0]

    if ( tail == GGG.EndArgument && !subscriptStack.length ) {
      // End of argument
      break
    } else if ( tail == GGG.Comma ) {
      // End of segment
      finishExpression()
      str = str.substring(1)
      continue
    } else if ( tail == GGG.SubscriptEnd && subscriptStack.length ) {
      str = str.substring(1)
      closeSubscript()
      continue
    } else if ( isSeparator( tail ) ) {
      // Meaningful seperator. A symbol that opens a subscript ("$m[:2]") gets
      // a blank slot first: the value after it is the range's end, not a lone
      // number with the ":" lost ($m[:2] would read the bare index 2). A hex
      // list or a string is complete by itself, so a symbol after one only
      // separates: "0G0A:5" is 10 then 5.
      if ( opened ) {
        pushNumber( NaN, "", false )
      } else if ( !numbers.length || symbols.length > numbers.length ) {
        str = str.substring(1)
        continue
      }
      str = str.substring(1)
      pushSymbol( tail )
      continue
    } else {
      finishExpression()
    }
  }

  // An unterminated subscript ($r[1) still ends with its reference: close every
  // one still open, which also returns the outer expression it sits in.
  while ( subscriptStack.length ) {
    closeSubscript()
  }
  finishExpression()

  return [ data, str ]
}
