import { isNumber, isString, toInt, utf8Length } from "../common/util"
import { FormatDecimals, FormatNumber } from "../ggg/Format"
import { ArgType, Command, CommandArgDescribed, Commands, GGG, GGGFail, HookArgs, Hooks } from "../ggg/Language"
import Matrix, { TextFails } from "../ggg/Matrix"
import { MemoryPool } from "../ggg/Memory"
import { MatrixRegisterDomain } from "../ggggx/Domains"
import { MatrixCells, MatrixFillText, MatrixRoom } from "../ggggx/MatrixWrite"
import { Side, SideDomain, SideList } from "./Domains"

//
// gggax -- text commands (docs/gggax.md): A40 join, A41 split, A42 fit, A45 is,
// A46 which, A47 number, A48 length.
//
// All seven work alike: V goes in, W is the buffer the answers go to, and P the
// first place there. Every answer is worked out before any is written, so W can
// also be read in V. A character is one Unicode code point. Mirrored by
// cxx/include/TextCommands.h.
//

export { GGGAXEnumGroupIndex, Side, SideDomain } from "./Domains"

export enum gggaxCodes {
  Join = "A40",
  Split = "A41",
  Fit = "A42",
  Is = "A45",
  Which = "A46",
  Number = "A47",
  Length = "A48",
}

// The letters that mean something of their own here.
enum Arg {
  Other = "B",
  Decimals = "D",
  From = "X",
  Side = "T",
  Otherwise = "N",
}

// The most decimals D gives, which is as many as fixed-point prints.
const MaxDecimals = 16

type Value = string | number
type Ref = string | number | undefined

const refFrom = ( value:any ) : Ref =>
  isString( value ) ? value : !isNumber( value ) ? undefined : Number.isNaN( value ) ? -1 : toInt( value )

const findMatrix = ( machine:any, ref:Ref ) : Matrix | undefined =>
  ref === undefined ? undefined : machine.getMatrix( ref )

// Where text is wanted a number does too: as P13 prints it, or with `decimals`.
const textOf = ( value:Value, decimals?:number ) : string =>
  isString( value ) ? value : decimals === undefined ? FormatNumber( value ) : FormatDecimals( value, decimals )

// The text in B. The last one counts, as in any argument that takes one.
const otherText = ( { others, decimals }:any ) : string|undefined =>
  others.length ? textOf( others[ others.length - 1 ], decimals ) : undefined

// Pay for `bytes` of new text, which is held until the answers are written.
// False when the machine refuses; it has reported why, or will.
function pay( { machine, state }:HookArgs, bytes:number ) : boolean {
  if ( !machine.meter.spendText( bytes ) ) return false
  state.held += bytes
  if ( machine.memory.fits( MemoryPool.Work, state.held ) ) return true
  machine.failText( TextFails.OutOfMemory )
  return false
}

// --- characters ---------------------------------------------------------------

const isSpace = ( text:string, at:number ) => " \t\r\n".includes( text.charAt( at ) )

// Without the spaces, tabs and line breaks around it.
function trim( text:string ) : string {
  let start = 0, end = text.length
  while ( start < end && isSpace( text, start ) ) start++
  while ( end > start && isSpace( text, end - 1 ) ) end--
  return text.slice( start, end )
}

// Go on `most` characters from `at`, or to the end of the text.
function walk( text:string, at:number, most = Infinity ) : { at:number, count:number } {
  let count = 0
  for ( ; count < most && at < text.length; count++ ) at += text.codePointAt( at )! > 0xFFFF ? 2 : 1
  return { at, count }
}

// --- the shape all seven share ------------------------------------------------

type Shape = {
  description:string,
  args:{ [ letter:string ]:CommandArgDescribed },
  // Whether the answers are text, which W then has to hold; else numbers.
  text:boolean,
  // How many places the answers can take; by default one for each value. With
  // Infinity they take all of them, and those left over become empty.
  places?:number,
  // The answers for the first `room` places, or undefined when it has failed.
  answers:( arg:HookArgs, room:number ) => Value[]|undefined,
}

function textCommand( { description, args, text, places, answers }:Shape ) : Command {
  const fill = places === Infinity
  return {
    description,
    keepsValues: true,
    args: {
      [GGG.Target]: { description: `buffer of ${ text ? "text" : "numbers" } the answers go to (index or name)`, domain: MatrixRegisterDomain },
      [GGG.Offset]: { description: "first place there, as for G20 (default the start)", format: "comma-list:axes=C,X,Y,Z", type: ArgType.Number },
      ...args,
    },
    [Hooks.Command]: ( { state } ) => {
      state.target = state.count = undefined
      state.offset = []
      state.values = []
      state.others = []
      state.size = state.decimals = state.side = state.otherwise = undefined
      state.from = 0
      state.held = 0
    },
    [Hooks.Code]: ( { state, code } ) => {
      if ( code === GGG.Offset ) state.offset = []
    },
    [Hooks.Value]: ( { state, code, value } ) => {
      switch ( code ) {
        case GGG.Target: state.target = refFrom( value ); return
        case GGG.Status: state.count = refFrom( value ); return
        case GGG.Value: state.values.push( value ); return
        case Arg.Other: state.others.push( value ); return
        case Arg.Side: state.side = SideList.get( value as Value )?.name ?? null; return
      }
      if ( !isNumber( value ) ) return
      switch ( code ) {
        case GGG.Offset: state.offset.push( Math.max( 0, toInt( value ) ) ); break
        case GGG.Size: state.size = Math.max( 0, toInt( value ) ); break
        case Arg.From: state.from = Math.max( 0, toInt( value ) ); break
        case Arg.Decimals: state.decimals = Math.min( MaxDecimals, Math.max( 0, toInt( value ) ) ); break
        case Arg.Otherwise: state.otherwise = value; break
      }
    },
    [Hooks.End]: arg => {
      const { machine, state } = arg
      const target = findMatrix( machine, state.target )
      const count = findMatrix( machine, state.count )
      if ( !target || ( args[ GGG.Status ] && state.count !== undefined && !count ) ) return machine.outputFail( GGGFail.BufferNotFound )
      if ( target.isText !== text ) return machine.outputFail( GGGFail.LimitExceeded, "text and numbers don't convert" )
      if ( args[ GGG.Status ] && count?.isText ) return machine.outputFail( GGGFail.LimitExceeded, "a buffer holds text" )

      // Answers past the end of W are passed over, so they aren't worked out.
      const room = MatrixRoom( target, state.offset, places ?? state.values.length )
      if ( !machine.work( room ) ) return

      const list = answers( arg, room )
      if ( !list ) return
      if ( text ) {
        if ( !MatrixFillText( machine, target, list as string[], { offset: state.offset, fill } ) ) return
      } else {
        let next = 0
        for ( const cell of MatrixCells( target, state.offset ) ) {
          if ( next >= list.length ) break
          target.write( list[ next++ ] as number, cell )
        }
      }
      if ( args[ GGG.Status ] && count?.size ) count.write( list.length, 0 )
      machine.outputOk()
    },
  }
}

// --- A40 join -----------------------------------------------------------------

// Every value as one text. With nothing to put between them they join as P13
// prints them: only two numbers in a row get a comma.
function join( arg:HookArgs, between?:string ) : string|undefined {
  const { values, decimals } = arg.state
  const parts:string[] = []
  for ( let i = 0; i < values.length; i++ ) {
    const comma = isNumber( values[ i ] ) && isNumber( values[ i - 1 ] )
    const part = ( i ? between ?? ( comma ? GGG.Comma : "" ) : "" ) + textOf( values[ i ], decimals )
    if ( !pay( arg, utf8Length( part ) ) ) return
    parts.push( part )
  }
  return parts.join( "" )
}

const JoinCommand = textCommand( {
  description: "Join many values into one text",
  text: true,
  places: 1,
  args: {
    [GGG.Value]: { description: "texts and numbers to join, in order", format: "comma-list:data;one-or-more" },
    [Arg.Other]: { description: "text to put between every two; without it they join as P13 prints them", type: ArgType.String },
    [Arg.Decimals]: { description: "decimals for each number (0 to 16); without it, as P13 prints it", type: ArgType.Number },
  },
  answers: ( arg, room ) => {
    const text = join( arg, otherText( arg.state ) )
    return text === undefined ? undefined : room ? [ text ] : []
  },
} )

// --- A41 split ----------------------------------------------------------------

// Where the piece that starts at `at` ends and the next one starts; undefined
// for the last piece.
type Cut = ( at:number ) => { end:number, next:number } | undefined

const cutAtSpaces = ( text:string ) : Cut => at => {
  let end = at
  while ( end < text.length && !isSpace( text, end ) ) end++
  let next = end
  while ( next < text.length && isSpace( text, next ) ) next++
  return end < text.length ? { end, next } : undefined
}

const cutAtText = ( text:string, separator:string ) : Cut => at => {
  const end = text.indexOf( separator, at )
  return end < 0 ? undefined : { end, next: end + separator.length }
}

const cutAtEveryCharacter = ( text:string ) : Cut => at => {
  const end = walk( text, at, 1 ).at
  return end < text.length ? { end, next: end } : undefined
}

const SplitCommand = textCommand( {
  description: "Split one text into many; the last place takes whatever is left",
  text: true,
  places: Infinity,
  args: {
    [GGG.Value]: { description: "text to split; several values are joined first, as A40 does", format: "comma-list:data;one-or-more" },
    [Arg.Other]: { description: "text to split at, \"\" for single characters; without it, runs of spaces, tabs and line breaks", type: ArgType.String },
    [GGG.Status]: { description: "buffer whose first cell gets the number of pieces", domain: MatrixRegisterDomain },
  },
  answers: ( arg, room ) => {
    const { machine, state } = arg
    const separator = otherText( state )
    const whole = join( arg )
    if ( whole === undefined ) return

    // The most characters the search can look at.
    const bytes = utf8Length( whole ), wanted = utf8Length( separator || " " )
    if ( bytes >= wanted && !machine.work( Math.floor( ( bytes - wanted + 1 ) * wanted / 8 ) ) ) return

    const text = separator === undefined ? trim( whole ) : whole
    // Only a separator leaves empty pieces.
    if ( !room || ( !text && !separator ) ) return []
    const cut = separator === undefined ? cutAtSpaces( text )
      : separator ? cutAtText( text, separator ) : cutAtEveryCharacter( text )
    const pieces:string[] = []
    for ( let at = 0;; ) {
      const found = pieces.length < room - 1 ? cut( at ) : undefined
      const piece = text.slice( at, found?.end )
      if ( !pay( arg, utf8Length( piece ) ) ) return
      pieces.push( piece )
      if ( !found ) return pieces
      at = found.next
    }
  },
} )

// --- A42 fit ------------------------------------------------------------------

const FitCommand = textCommand( {
  description: "Cut or pad each text to a size",
  text: true,
  args: {
    [GGG.Value]: { description: "texts to fit", format: "comma-list:data;one-or-more" },
    [GGG.Size]: { description: "characters to keep, and with T to pad to (default all)", type: ArgType.Number },
    [Arg.From]: { description: "character to start from (default 0)", type: ArgType.Number },
    [Arg.Side]: { description: "side the text sits on; without it, nothing is padded", domain: SideDomain },
    [Arg.Other]: { description: "text to pad with, repeated (default a space)", type: ArgType.String },
    [Arg.Decimals]: { description: "decimals for each number (0 to 16); without it, as P13 prints it", type: ArgType.Number },
  },
  answers: ( arg, room ) => {
    const { machine, state: { values, size, from, side, decimals } } = arg
    if ( side === null ) return machine.outputFail( GGGFail.LimitExceeded, "unknown side" )
    const filler = otherText( arg.state ) ?? " "
    const fillerCount = walk( filler, 0 ).count
    const fillerBytes = utf8Length( filler )
    const fitted:string[] = []

    // How many whole fillers `count` characters take, and the part of one after.
    const padding = ( count:number ) => ( {
      whole: Math.floor( count / fillerCount ),
      part: filler.slice( 0, walk( filler, 0, count % fillerCount ).at ),
    } )

    for ( const value of values.slice( 0, room ) ) {
      const text = textOf( value, decimals )
      if ( !machine.meter.spendText( utf8Length( text ) ) ) return
      const start = walk( text, 0, from ).at
      const kept = walk( text, start, size )
      const body = text.slice( start, kept.at )
      const missing = side && size !== undefined && fillerCount ? size - kept.count : 0
      const before = side === Side.Right ? missing : side === Side.Center ? Math.floor( missing / 2 ) : 0
      const left = missing ? padding( before ) : undefined
      const right = missing ? padding( missing - before ) : undefined
      const bytes = left && right
        ? ( left.whole + right.whole ) * fillerBytes + utf8Length( left.part ) + utf8Length( right.part ) : 0
      if ( !pay( arg, utf8Length( body ) + bytes ) ) return
      fitted.push( left && right
        ? filler.repeat( left.whole ) + left.part + body + filler.repeat( right.whole ) + right.part : body )
    }
    return fitted
  },
} )

// --- A45 is, A46 which --------------------------------------------------------

// The place in B of the text each of V is the same as, or -1.
function placesOf( { machine, state }:HookArgs, room:number ) : number[]|undefined {
  const others = state.others.map( ( value:Value ) => textOf( value ) )
  const lengths = others.map( utf8Length )
  const found:number[] = []
  for ( const value of state.values.slice( 0, room ) ) {
    const text = textOf( value ), bytes = utf8Length( text )
    let place = -1
    for ( let i = 0; i < others.length && place < 0; i++ ) {
      const same = lengths[ i ] === bytes          // only then are characters compared
      if ( !machine.work( 1 + ( same ? bytes >> 3 : 0 ) ) ) return
      if ( same && others[ i ] === text ) place = i
    }
    found.push( place )
  }
  return found
}

const IsCommand = textCommand( {
  description: "Tell whether each text is one of those in B: 1 or 0",
  text: false,
  args: {
    [GGG.Value]: { description: "texts to look for", format: "comma-list:data;one-or-more" },
    [Arg.Other]: { description: "texts to compare with", format: "comma-list:data;one-or-more" },
  },
  answers: ( arg, room ) => placesOf( arg, room )?.map( place => place < 0 ? 0 : 1 ),
} )

const WhichCommand = textCommand( {
  description: "Find each text in B: the place of the first that is the same",
  text: false,
  args: {
    [GGG.Value]: { description: "texts to look for", format: "comma-list:data;one-or-more" },
    [Arg.Other]: { description: "texts to look in", format: "comma-list:data;one-or-more" },
    [Arg.Otherwise]: { description: "answer for a text that isn't there (default -1)", type: ArgType.Number },
  },
  answers: ( arg, room ) => placesOf( arg, room )?.map( place => place < 0 ? arg.state.otherwise ?? -1 : place ),
} )

// --- A47 number ---------------------------------------------------------------

// A whole text that is a number, as A40 writes one. Names and hex lists are left
// to the language itself: a typed "K" is a letter, not 1.
const decimal = /^[-+]?(?:(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?|∞)$/i

function numberFrom( text:string ) : number {
  text = trim( text )
  if ( !decimal.test( text ) ) return NaN
  return text.endsWith( "∞" ) ? ( text[0] === "-" ? -Infinity : Infinity ) : Number( text )
}

const NumberCommand = textCommand( {
  description: "Read each text as a number",
  text: false,
  args: {
    [GGG.Value]: { description: "texts to read; spaces around the number are fine", format: "comma-list:data;one-or-more" },
    [Arg.Otherwise]: { description: "answer for a text that isn't a number (default ∅)", type: ArgType.Number },
  },
  answers: ( { machine, state: { values, otherwise = NaN } }, room ) => {
    const numbers:number[] = []
    for ( const value of values.slice( 0, room ) ) {
      if ( isString( value ) && !machine.meter.spendText( utf8Length( value ) ) ) return
      const number = isString( value ) ? numberFrom( value ) : value
      numbers.push( Number.isNaN( number ) ? otherwise : number )
    }
    return numbers
  },
} )

// --- A48 length ---------------------------------------------------------------

const LengthCommand = textCommand( {
  description: "Count the characters in each text",
  text: false,
  args: {
    [GGG.Value]: { description: "texts to measure", format: "comma-list:data;one-or-more" },
  },
  answers: ( { machine, state }, room ) => {
    const lengths:number[] = []
    for ( const value of state.values.slice( 0, room ) ) {
      const text = textOf( value )
      if ( !machine.meter.spendText( utf8Length( text ) ) ) return
      lengths.push( walk( text, 0 ).count )
    }
    return lengths
  },
} )

export const gggaxCommands : Commands = {
  [gggaxCodes.Join]: JoinCommand,
  [gggaxCodes.Split]: SplitCommand,
  [gggaxCodes.Fit]: FitCommand,
  [gggaxCodes.Is]: IsCommand,
  [gggaxCodes.Which]: WhichCommand,
  [gggaxCodes.Number]: NumberCommand,
  [gggaxCodes.Length]: LengthCommand,
}

export default gggaxCommands
