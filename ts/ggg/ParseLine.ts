import { FormatPrimitive } from "./Format"
import { GGG, Token, ParseOptions } from "./Language"
import ParseArg from "./ParseArg"

function formatCommand( token:Token ) {
  const {
    code,
    data,
  } = token

  const value = data[0]
  const valueStr = FormatPrimitive( value )

  return `${code}${valueStr}`
}

// Quotes and backticks open a string only in a value. Where an argument's letter
// is due they mean nothing, as in C++, and don't hide a comment.
function commentIndexOutsideString( str:string ) {
  let quoted = false
  let inValue = false
  let depth = 0
  let escaped = false
  for ( let i = 0; i < str.length; i++ ) {
    const char = str[i]
    if ( escaped ) {
      escaped = false
      continue
    }
    if ( quoted && char === GGG.Escape ) {
      escaped = true
      continue
    }
    if ( quoted ) {
      quoted = char !== GGG.Quote
      continue
    }
    if ( char === GGG.Comment ) return i
    // Nor is there a string inside a subscript.
    if ( char === GGG.Subscript && /\$\w*@?$/.test( str.substring( 0, i ) ) ) depth++
    else if ( char === GGG.SubscriptEnd && depth ) depth--
    if ( depth ) continue
    if ( char === " " ) inValue = false
    else if ( /[a-z]/i.test( char ) ) inValue = true
    else if ( !inValue ) continue
    else if ( char === GGG.Quote ) quoted = true
    else if ( char === GGG.StringToEOL ) return -1
  }
  return -1
}

export default function ParseLine( str:string, options:ParseOptions = {} ) : [ Token, string ] {
  const { keepComments = true } = options
  const args:Token[] = []
  let command = ""
  let comment = ""
  let remain = ""

  const endIndex = str.indexOf( GGG.End )

  if ( endIndex != -1 ) {
    remain = str.substring(endIndex+1)
    str = str.substring(0,endIndex)
  }

  const commentIndex = commentIndexOutsideString( str )
  if ( commentIndex != -1 ) {
    if ( keepComments ) {
      comment = str.substring(commentIndex)
    }
    str = str.substring(0,commentIndex)
  }

  // Raw command source (comments and the trailing newline already stripped),
  // kept verbatim so flow-control frames can re-enqueue a captured body as
  // authoritative source. See Machine.enqueueLines / gggtx procedures.
  const source = str.trim()

  let col = 1

  while ( str ) {
    const [ token, tokenRemain ] = ParseArg( str, options, col )
    if ( token ) {
      args.push( token )
      col += str.length - tokenRemain.length 
      str = tokenRemain
      continue
    }
    // Text that starts no argument ("V1, 2 R3") is passed over up to the next
    // letter or space, not the rest of the line with it. A line that starts with one is no command at all.
    const stray = args.length && /^\s*[^a-z\s]+/i.exec( str )
    if ( !stray ) break
    col += stray[0].length
    str = str.substring( stray[0].length )
  }

  if ( args.length ) {
    const first = args.shift()
    if ( first )
      command = formatCommand( first )
  }

  const line:Token = {
    command,
    args,
    comment,
    source
  }

  return [ line, remain ]
}
