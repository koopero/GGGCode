
import { Command, GGG } from "../ggg/Language"
import { ArgsBufferRef, ArgsBufferStorage,
  ArgsDimension, ArgsName, ArgsPosition, ArgsSize, ArgsEncoding } from "./common"
import { ArgType } from "../ggg/Language"

import { MatrixListForNamespace } from "./MatrixList"
import { MatrixInitHooks } from "./MatrixInit"
import { MatrixWatchHooks } from "./MatrixWatch"
import { MatrixReadForNamespace } from "./MatrixRead"
import { MatrixDisplayHooks } from "./MatrixDisplay"
import { GXCommandNumbers, GXNamespace, GXNamespaceArg } from "./GXLanguage"
import { MatrixWriteHooks } from "./MatrixWrite"
import { MatrixBlitHooks } from "./MatrixBlit"
import { MatrixConvolveHooks } from "./MatrixConvolve"
import { MatrixMapHooks } from "./MatrixMap"
import {
  ArgumentKind,
} from "../ggg/EnumRepository"
import {
  ConvolveModeDomain,
  EdgeDomain,
  FilterDomain,
  MatrixRegisterDomain,
  OperatorDomain,
  TransformDomain,
} from "./Domains"


function GXCommandsForNamespace( namespace?: GXNamespaceArg ) {
  namespace = namespace || GXNamespace
  const { MatrixReadHooks } = MatrixReadForNamespace( namespace )
  const { MatrixListHooks } = MatrixListForNamespace( namespace )
  const { code } = namespace
  const {
    MatrixInit,
    MatrixList,
    MatrixListResponse,
    MatrixRead,
    MatrixWrite,
    MatrixBlit,
    MatrixConvolve,
    MatrixMap,
    MatrixDisplay,
    MatrixWatch
  } = namespace.index || GXCommandNumbers
  const commands : Record<string, Command> = {}


  if ( MatrixList ) {
    commands[ `${code}${MatrixList}` ] = {
      description: "List buffers",
      responds: {
        [`${code}${MatrixListResponse}`]: "Matrix rows listed.",
        ...( MatrixInit ? { [`${code}${MatrixInit}`]: "Replayable header, one per buffer." } : {} ),
        "OK": "Buffers listed successfully.",
      },
      ...MatrixListHooks,
    }
  }

  if ( MatrixInit ) {
    commands[ `${code}${MatrixInit}` ] = {
      description: "Init buffer",
      args: {
        [GGG.Register]: ArgsBufferRef,
        [GGG.Storage]: ArgsBufferStorage,
        [GGG.Size]: ArgsDimension,
        [GGG.Alias]: ArgsName,
        [GGG.Value]: {
          description: "Values to write from the first cell, as G20 after the reshape: numbers, or strings in a text buffer. With no S, a new buffer takes one cell per value.",
          type: ArgType.Number,
          format: "comma-list:number;one-or-more",
        },
        [GGG.Repeat]: {
          description: "Repeat V to fill the buffer.",
          kind: ArgumentKind.Boolean,
        },
      },
      keepsValues: true,
      ...MatrixInitHooks,
    }
  }

  if ( MatrixRead ) {
    commands[ `${code}${MatrixRead}` ] = {
      description: "Read from buffer.",
      responds: {
        ...( MatrixWrite ? { [`${code}${MatrixWrite}`]: "Replayable buffer write." } : {} ),
        "OK": "Buffer read successfully.",
      },
      args: {
        [GGG.Register]: ArgsBufferRef,
        [GGG.Encoding]: ArgsEncoding,
        [GGG.Offset]: ArgsPosition,
        [GGG.Size]: ArgsSize,
      },
      ...MatrixReadHooks,
    }
  }

  if ( MatrixDisplay ) {
    commands[ `${code}${MatrixDisplay}` ] = {
      description: "Emit the whole buffer to the host display.",
      responds: {
        "OK": "Display event emitted.",
      },
      args: {
        [GGG.Register]: ArgsBufferRef,
      },
      ...MatrixDisplayHooks,
    }
  }

  if ( MatrixWrite ) {
    commands[ `${code}${MatrixWrite}` ] = {
      description: "Write to buffer.",
      examples: [
        { source: "GK", description: "Repeat to size." },
      ],
      args: {
        [GGG.Register]: ArgsBufferRef,
        [GGG.Offset]: ArgsPosition,
        [GGG.Value]: {
          description: "Values to write: numbers, or strings in a text buffer.",
          type: ArgType.Number,
          format: "comma-list:number;one-or-more",
        },
        [GGG.Operator]: {
          description: "Write operator.",
          domain: OperatorDomain,
        },
        [GGG.Repeat]: {
          description: "Repeat values to size. Give G before V: values that come before it are written once.",
          kind: ArgumentKind.Boolean,
        }
      },

      ...MatrixWriteHooks
    }
    
  }

  if ( MatrixBlit ) {
    commands[ `${code}${MatrixBlit}` ] = {
      description: "Blit (transform-copy) between buffers.",
      args: {
        [GGG.Register]: ArgsBufferRef,
        [GGG.Target]: {
          description: "Destination buffer (index or name).",
          domain: MatrixRegisterDomain,
        },
        [GGG.Transform]: {
          description: "Transform coefficients (per mode): box = source min,max pairs; map = (srcAxis,min,max) triples per dest axis; affine = matrix; offset = source pixel offsets.",
          type: ArgType.Number,
          format: "comma-list:number;one-or-more",
        },
        [GGG.Storage]: {
          description: "Transform mode: box (default) / affine / map / offset (index or name).",
          domain: TransformDomain,
        },
        [GGG.Offset]: ArgsPosition,
        [GGG.Size]: ArgsSize,
        [GGG.Dimension]: ArgsDimension,
        [GGG.Operator]: {
          description: "Combine operator into the destination cell.",
          domain: OperatorDomain,
        },
        [GGG.Failure]: {
          description: "Per-axis filter (list, continue-last): 0 linear / 1 nearest / 2 mean / 3 min / 4 max / 5 add.",
          domain: FilterDomain,
          format: "comma-list:enum;continue-last",
        },
        [GGG.Encoding]: {
          description: "Per-axis edge (list, continue-last): 0 loop / 1 hold / 2 mirror / 3 zero.",
          domain: EdgeDomain,
          format: "comma-list:enum;continue-last",
        },
      },
      keepsValues: true,
      ...MatrixBlitHooks,
    }
  }

  if ( MatrixConvolve ) {
    commands[ `${code}${MatrixConvolve}` ] = {
      description: "Convolve (correlate) a buffer with a kernel buffer.",
      args: {
        [GGG.Register]: ArgsBufferRef,
        [GGG.Target]: {
          description: "Destination buffer (index or name); must differ from the source and kernel.",
          domain: MatrixRegisterDomain,
        },
        [GGG.Transform]: {
          description: "Kernel buffer (index or name); its dims are the kernel size per spatial axis.",
          domain: MatrixRegisterDomain,
        },
        [GGG.Storage]: {
          description: "Mode: add (default) / normalized / min / max (index or name).",
          domain: ConvolveModeDomain,
        },
        [GGG.Value]: {
          description: "Kernel anchor per axis: the kernel cell over each destination cell (default floor(size/2)).",
          type: ArgType.Number,
          format: "comma-list:number;one-or-more",
        },
        [GGG.Offset]: ArgsPosition,
        [GGG.Size]: ArgsSize,
        [GGG.Dimension]: ArgsDimension,
        [GGG.Operator]: {
          description: "Combine operator into the destination cell.",
          domain: OperatorDomain,
        },
        [GGG.Encoding]: {
          description: "Per-axis edge (list, continue-last): 0 loop / 1 hold / 2 mirror / 3 zero (outside taps take no part).",
          domain: EdgeDomain,
          format: "comma-list:enum;continue-last",
        },
      },
      keepsValues: true,
      ...MatrixConvolveHooks,
    }
  }

  if ( MatrixMap ) {
    commands[ `${code}${MatrixMap}` ] = {
      description: "Map each source value through a lookup table buffer.",
      args: {
        [GGG.Register]: ArgsBufferRef,
        [GGG.Target]: {
          description: "Destination buffer (index or name); may be the source, must differ from the table.",
          domain: MatrixRegisterDomain,
        },
        [GGG.Transform]: {
          description: "Table buffer (index or name): D channel axes (or none), then T lookup axes.",
          domain: MatrixRegisterDomain,
        },
        [GGG.Storage]: {
          description: "Lookup rank: how many lookup axes the table has, so how many source values make one position (default 1).",
          type: ArgType.Number,
        },
        [GGG.Value]: {
          description: "Domain lo,hi per lookup axis (continue-last): the source values that land on the first and last table cells (default 0,N-1).",
          type: ArgType.Number,
          format: "comma-list:number;one-or-more",
        },
        [GGG.Failure]: {
          description: "Per-lookup-axis filter (list, continue-last): 0 linear (default) / 1 nearest (the cell at or below); fold filters are refused.",
          domain: FilterDomain,
          format: "comma-list:enum;continue-last",
        },
        [GGG.Encoding]: {
          description: "Per-lookup-axis edge for values off the table (list, continue-last): 0 loop / 1 hold (default) / 2 mirror / 3 zero.",
          domain: EdgeDomain,
          format: "comma-list:enum;continue-last",
        },
        [GGG.Offset]: ArgsPosition,
        [GGG.Size]: ArgsSize,
        [GGG.Dimension]: ArgsDimension,
        [GGG.Operator]: {
          description: "Combine operator into the destination cell.",
          domain: OperatorDomain,
        },
      },
      keepsValues: true,
      ...MatrixMapHooks,
    }
  }

  if ( MatrixWatch ) {
    commands[ `${code}${MatrixWatch}` ] = {
      description: "Report what changed in a buffer since the last watch.",
      responds: {
        ...( MatrixInit ? { [`${code}${MatrixInit}`]: "Replayable header, on the first watch or a shape change." } : {} ),
        ...( MatrixWrite ? { [`${code}${MatrixWrite}`]: "Replayable write, one per changed region." } : {} ),
        "OK": "Changes reported.",
      },
      args: {
        [GGG.Register]: ArgsBufferRef,
        [GGG.Encoding]: ArgsEncoding,
        [GGG.Offset]: ArgsPosition,
        [GGG.Size]: ArgsSize,
      },
      ...MatrixWatchHooks,
    }
  }

  return commands
}

const GXCommands = GXCommandsForNamespace()
export { GXCommands }
