import { isNumber, isString } from "../common/util"
import { FormatNumber, FormatNumberFirst, FormatNumberSubsequent } from "../ggg/Format"
import { HookArgs, Hooks, CommandConvention } from "../ggg/Language"
import { GGG } from "../ggg/Language"
import { ggggxEncodingOptions } from "../ggggx/GXLanguage"
import { EncodingDomain } from "../ggggx/Domains"
import { PrintPrefix } from "./PrintDefs"

// An E that begins with this is printed like any other argument.
const EncodingEscape = -1

function PrintNumbersHookCommand( arg: HookArgs ): void {
  const { state } = arg
  state.needSeperator = false
  // Without this, one line's E would set the encoding of every later one.
  state.encoding = undefined
}

function PrintNumbersHookCode( arg: HookArgs ): void {
  const { state } = arg
  state.firstValue = true
  state.firstEncoding = true
  state.writeEncoding = false
  state.wroteCode = false
}

function *valueToNumber( value: number|string|undefined ) : Generator<number> {
  if ( typeof value === "number" ) {
    yield value
  } else if ( typeof value === "string" ) {
    for ( const char of value ) {
      const point = char.codePointAt( 0 )
      if ( isNumber( point ) ) {
        yield point
      }
    }
  }
}

function PrintNumbersHookValue( arg: HookArgs ): void {
  const { state, code, value, machine } = arg

  if ( code === GGG.Encoding && !state.writeEncoding ) {
    // The same encodings as G10's E. Anything unknown is decimal.
    if ( state.firstEncoding && value === EncodingEscape ) state.writeEncoding = true
    else state.encoding = ggggxEncodingOptions.get( value as string|number )?.encoding
    state.firstEncoding = false
    return
  }

  const { wroteCode, needSeperator, encoding } = state

  if ( !wroteCode ) {
    if ( needSeperator ) {
      machine.output( GGG.EndArgument )
    }
    machine.output( code )
    state.wroteCode = true
    state.needSeperator = true
  }


  for ( const number of valueToNumber( value ) ) {
    if ( state.firstValue ) {
      machine.output( FormatNumberFirst( number, encoding ) )
    } else {
      machine.output( FormatNumberSubsequent( number, encoding ) )
    }
    state.firstValue = false
  }
}

function PrintNumbersHookEnd( arg: HookArgs ): void {
  const { state, machine } = arg
  machine.output( GGG.End )
  machine.outputOk()
}

function PrintStringHookCommand( arg: HookArgs ): void {
  const { state, machine } = arg
  state.afterNumber = false
  machine.output( GGG.Comment )
}

// A line break would end the comment, and the rest would read as output of its
// own: a forged OK. It prints as a space.
const inComment = ( text: string ) => text.replace( /[\r\n]/g, " " )

// Text and numbers in the order given. Two numbers in a row have a comma between
// them, as in a list; text joins what is next to it.
function PrintStringHookValue( arg: HookArgs ): void {
  const { state, value, machine } = arg
  if ( isNumber( value ) ) {
    machine.output( ( state.afterNumber ? GGG.Comma : "" ) + FormatNumber( value ) )
    state.afterNumber = true
  } else if ( isString( value ) ) {
    machine.output( inComment( value ) )
    state.afterNumber = false
  }
}

function PrintStringHookEnd( arg: HookArgs ): void {
  const { machine } = arg
  machine.output( GGG.End )
  machine.outputOk()
}

type PrintMakeCommandsArgs = {
  prefix: string
  printNumbers: number
  printString: number
}

const PrintMakeCommandsDefaults = {
  prefix: PrintPrefix,
  printNumbers: CommandConvention.Read,
  printString: CommandConvention.Display,
}

export function PrintMakeCommands( args: PrintMakeCommandsArgs = PrintMakeCommandsDefaults ) {
  const result = {}
  const { prefix, printNumbers, printString } = args
  if ( printNumbers ) {
    const command = `${prefix}${printNumbers}`
    result[command] = {
      command,
      description: "Print args as numbers.",
      args: {
        [GGG.Encoding]: {
          description: "Encoding for the arguments after it (index or name); default decimal. E-1,... prints E itself.",
          domain: EncodingDomain,
        },
      },
      [Hooks.Command]: PrintNumbersHookCommand,
      [Hooks.Code]: PrintNumbersHookCode,
      [Hooks.Value]: PrintNumbersHookValue,
      [Hooks.End]: PrintNumbersHookEnd,
    }
  }

  if ( printString ) {
    const command = `${prefix}${printString}`
    result[command] = {
      command,
      description: "Print text and numbers as a comment.",
      [Hooks.Command]: PrintStringHookCommand,
      [Hooks.Value]: PrintStringHookValue,
      [Hooks.End]: PrintStringHookEnd
    }
  }
  return result
}

const PrintCommands = PrintMakeCommands()
export default PrintCommands

