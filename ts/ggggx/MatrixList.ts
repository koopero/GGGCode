
import { HookArgs, Hooks } from "../ggg/Language"
import Matrix from "../ggg/Matrix"
import { GXCommandNumbers, GXNamespaceArg } from "./GXLanguage"
import { MatrixReadForNamespace } from "./MatrixRead"

export function MatrixListForNamespace( namespace?: GXNamespaceArg ) {
  if ( "string" === typeof namespace ) {
    namespace = { code: namespace }
  }
  namespace = namespace || { code: "" }

  const { code = "" } = namespace

  const { MatrixListResponse } = namespace.index || GXCommandNumbers
  const { MatrixReadCode } = MatrixReadForNamespace( namespace )

  function commandName( command: number ) {
    return code+command
  }

  function MatrixListHookEnd( arg: HookArgs ) {
    const { machine } = arg

    machine.output( { code: commandName( MatrixListResponse ), comment: "List buffers", eol: true } )

    // One replayable G30 header per matrix register: the same line a full read
    // starts with (MatrixReadCode's header, no data). A client learns each
    // buffer's index, name, size and storage from it, and running the lines on
    // another machine recreates the buffers (zeroed).
    const registers = machine.getRegisterList( Matrix )
    for ( const matrix of registers.values() ) {
      if ( !( matrix instanceof Matrix ) ) continue
      for ( const line of MatrixReadCode( matrix, { header: true, data: false } ) ) {
        machine.output( { ...line, eol: true } )
      }
    }

    machine.outputOk()
  }

  const MatrixListHooks = {
    [Hooks.End]: MatrixListHookEnd,
  }

  return { MatrixListHooks }
}


export const { MatrixListHooks } = MatrixListForNamespace()
