import { isArray, isDefined, isNumber, isObject, isString, utf8Length } from "../common/util"
import { min, max, floor, ceil, toNorm8, toVector } from "../common/math"
import { EventEmitter } from "../common/events"
import { Dimensions, VecArg, DimArg } from "./Language"
import SaveImageData, { ImageData, SaveImageDataOptions, ImageDataArg } from "../ggggx/SaveImageData"
import { DimAsked, DimFrom, DimIterate, DimOffset, DimPad, DimSize } from "./Dim"
import { StorageFromDepth, StorageNormValue, StorageValueNorm } from "../ggggx/Storage"
import { StorageGet, StorageProps, StorageType } from "../ggggx/Storage"
import { MatrixEvents } from "../ggggx/GXLanguage"

function DataArgIterate( vec, callback ) {
  for ( let i = 0; i < vec.length; i++ ) {
    callback( vec[i], i )
  }
}


export type MatrixProps = string | number | {
  storage?: StorageProps,
  index?: number,
  name?: string,
  dim?: DimArg,
  data?: number[] | string[],
}

// Why a value a program gives can't go in a text buffer. Mirrored by TextFails in
// cxx/include/Matrix.h.
export enum TextFails {
  NotText = "not text",
  TooLong = "text too long",
  OutOfMemory = "out of memory",
}

type ggggxReadVecArg = number | number[] | { [key:string]:number }

const BufferDefaults = {
  index: -1,
  name: "",
  storage: 0,
  // Empty = an unsized matrix (size 0). Previously [1,1,1,1], which only worked
  // because trailing-1 dims collapsed all the way to []; now that the collapse
  // keeps the last dimension, [] is the explicit way to mean "no data yet".
  dim: [],
}

type resizeProps = {
  dim?: DimArg,
  storage?: StorageProps,
  resample?: boolean,
  data?:number[], 
  dimension?: number,
}

export type clearOptions = VecArg | {
  data?: VecArg,
  storage?: StorageProps,
  dim?: DimArg,
}

export default class Matrix extends EventEmitter {
  name:string = ""
  index:number = -1
  size:number = 0 
  dim: Dimensions
  data: any
  storage:StorageType
  // Set by the host to fix this matrix's shape and storage: G30 may rename it,
  // but any change of size or storage fails, and resize() refuses.
  locked:boolean = false
  // Bytes of UTF-8 all the cells hold together, in a text matrix.
  textBytes:number = 0

  constructor( props : MatrixProps = BufferDefaults ) {
    super()

    if ( !isObject( props ) ) {
      props = { storage: props }
    }

    const { 
      index = -1,
      name = "",
      dim = [],
      storage = 0,
      data = [],
    } = props

    this.index = index
    this.name = name
    this.resize( { dim, storage } )
    if ( data && data.length ) {
      if ( this.isText ) this.writeText( data as string[] )
      else this.write( data as number[] )
    }
  }

  // Cells are strings: readText and writeText reach them. Reading or writing
  // them as numbers does nothing.
  get isText() : boolean {
    return !!this.storage?.text
  }

  getDimensions() {
    return this.dim
  }

  getSize() {
    return this.size
  }

  // The shape and storage a resize would give, and whether that is what the
  // matrix has now. A missing or zero axis keeps its current extent.
  resizeTarget( props: resizeProps | DimArg ) : { dim: Dimensions, storage: StorageType, same: boolean } {
    if ( isArray( props ) || isNumber( props ) ) {
      props = { dim: props }
    }

    const current = this.dim || []

    let { dim:dimArg, storage:storageArg } = props as resizeProps
    const dim = dimArg ? DimAsked( dimArg ) : [ ...current ]
    storageArg = storageArg ?? this.storage?.name ?? 0
    const storage = StorageGet( storageArg as string | number )

    if ( !storage ) {
      throw new Error( `Matrix.resize: storage type not found: ${storageArg}` )
    }


    // An unsized matrix (dim []) holds nothing, so it never matches a request:
    // counting its missing dimensions as 1 would make [1] look unchanged and
    // leave a one-value buffer with no storage.
    let dimsMatch = current.length > 0
    for( let dimIndex = 0; dimIndex < dim.length || dimIndex < current.length; dimIndex++ ) {
      const thisDimValue = current[dimIndex] >= 1 ? current[dimIndex] : 1
      const dimValue = dim[dimIndex] >= 1 ? dim[dimIndex] : thisDimValue
      dim[dimIndex] = dimValue
      if ( dimValue != thisDimValue ) {
        dimsMatch = false
      }
    }

    while( dim.length > 1 && dim[dim.length-1] == 1 ) {
      dim.pop()
    }

    return { dim, storage, same: storage.name === this.storage?.name && dimsMatch }
  }

  // Change shape and/or storage, keeping each cell whose coordinate is inside
  // both shapes. False when nothing changes, or when the host locked the matrix.
  resize( props: resizeProps | DimArg ) {
    this.dim = this.dim || []
    const { dim, storage, same } = this.resizeTarget( props )

    if ( same || this.locked ) {
      return false
    } 

    const { dataClass } = storage
    const size = DimSize( dim )
    const data = new dataClass( size )
    // Text and numbers don't turn into each other: such a change empties the cells.
    const { isText } = this
    let textBytes = 0

    if ( storage.text ) data.fill( "" )
    if ( this.data && this.storage && isText === !!storage.text ) {
      const oldDim = this.dim
      for ( const coord of DimIterate( dim ) ) {
        // Keep a cell only where its coordinate lies inside the old shape too;
        // reading by coordinate alone would let axis 0 run on into the next
        // row (DimOffset leaves axis 0 unbounded).
        let inside = true
        for ( let axis = 0; axis < coord.length; axis++ ) {
          if ( coord[axis] >= ( oldDim[axis] >= 1 ? oldDim[axis] : 1 ) ) { inside = false; break }
        }
        if ( isText ) {
          if ( !inside ) continue
          const text = this.readText( coord ) || ""
          const bytes = utf8Length( text )
          // Never cut: a text the new storage has no room for is left out whole.
          if ( storage.longest && bytes > storage.longest ) continue
          data[ DimOffset( dim, coord ) ] = text
          textBytes += bytes
          continue
        }
        const value = inside ? this.read( coord, 0 ) as number : 0

        const norm = StorageValueNorm( storage, value )
        const index = DimOffset( dim, coord )
        if ( index >= 0 && index < data.length ) {

          data[ index ] = norm
        }
      }
    } else if ( !storage.text ) {
      data.fill( 0 )
    }

    this.textBytes = textBytes
    this.size = size
    this.dim = dim
    this.data = data
    this.storage = storage
    this.emit( MatrixEvents.Resize, { dim, size, storage } )

    return true
  }

  // Go back to an earlier shape and storage exactly, dropping axes added since.
  restoreShape( dim:Dimensions, storage:string ) {
    if ( !dim.length ) {
      this.dim = []
      this.size = 0
      this.textBytes = 0
      this.data = new this.storage.dataClass( 0 )
      return
    }
    // resize() keeps the axes it isn't given, so name them all.
    const full = [ ...dim ]
    while ( full.length < this.dim.length ) full.push( 1 )
    this.resize( { dim: full, storage } )
  }

  offset( ...args ) {
    const { dim } = this
    return DimOffset( dim, ...args )
  }

  rectangle() {
    const { dim } = this
    const [ , width, height ] = dim
    return { width, height }
  }

  *coords( dimensions = 1 ) {
    const { dim, size } = this
    const { length } = dim
    const coord:number[] = []
    let stride = 1
    for ( let i = 0; i < dimensions; i++ ) {
      coord.push( 0 )
      stride *= dim[i]
    }
    for ( let i = dimensions; i < length; i++ ) {
      coord.push( 0 )
    }

    for ( let index = 0; index < size; index+=stride ) {
      yield [...coord]
      for ( let dimIndex = dimensions; dimIndex < length; dimIndex++ ) {
        let value = coord[dimIndex]
        value ++
        if ( value >= dim[dimIndex] ) {
          value = 0
          coord[dimIndex] = value
        } else {
          coord[dimIndex] = value
          break
        }
      }
    }
  }

  clear( options: clearOptions = {} ) {

    if ( isNumber( options ) || isArray( options ) ) {
      options = { data: options }
    }

    if ( isObject( options ) ) {
      let { data, storage, dim } = options
      if ( ( !this.dim || !this.size ) && data as number[] ) {
        dim = dim || DimFrom( ( data as number[]).length )
      }
      if ( storage || dim ) {
        this.resize( { dim, storage } )
      }
      if ( data ) {
        this.clearData( data )
      }
    }

  }

  clearData( value:VecArg = 0 ) {
    value = toVector( value )

    if ( value.length < 1 || this.isText )
      return

    const stride = value.length
    const { data, dim, size } = this
    let start = -1
    let end = -1

    for ( let i = 0; i < size; i+=stride ) {
      for ( let j = 0; j < stride; j++ ) {
        if ( data[i+j] != value[j] ) {
          data[i+j] = value[j]
          start = start == -1 ? i : start
          end = i + stride
        }
      }
    }

    if ( start >= 0 ) {
      this.emit( MatrixEvents.RegionChange, [ start, end ] )
      return true
    }

    return false
  }

  write( value:VecArg = [], coord:VecArg = 0 ) : boolean {
    value = toVector( value )
    const { dim, data, storage } = this
    const coordIndex = DimOffset( dim, coord )

    if ( coordIndex == -1 || this.isText ) return false

    let start = -1
    let end = -1

    DataArgIterate( value, ( value, index ) => {
      const norm = StorageValueNorm( storage, value )
      const dataIndex = index + coordIndex

      if ( dataIndex >=0 && dataIndex < data.length ) {
        if ( data[ dataIndex ] != norm ) {
          data[ dataIndex ] = norm
          start = start == -1 ? dataIndex : start
          end = dataIndex + 1
        }
      }
    })

    if ( start >= 0 ) {
      this.emit( MatrixEvents.RegionChange, [ start, end ] )
      return true
    }

    return false
  }

  // Put text in one cell, or a list of texts in the cells from `coord` on. A text
  // longer than the storage allows is left out. True when a cell changed.
  writeText( text:string|string[], coord:VecArg = 0 ) : boolean {
    const first = DimOffset( this.dim, coord )
    if ( first == -1 || !this.isText ) return false
    const { data, storage: { longest } } = this
    let start = -1
    let end = -1

    ;( isArray( text ) ? text : [ text ] ).forEach( ( item, at ) => {
      const index = first + at
      if ( !( index >= 0 && index < data.length ) || !isString( item ) || data[ index ] === item ) return
      const bytes = utf8Length( item )
      if ( longest && bytes > longest ) return
      this.textBytes += bytes - utf8Length( data[ index ] )
      data[ index ] = item
      start = start == -1 ? index : start
      end = index + 1
    } )

    if ( start < 0 ) return false
    this.emit( MatrixEvents.RegionChange, [ start, end ] )
    return true
  }

  // The text in a cell; undefined outside the matrix, or when it holds numbers.
  readText( coord:VecArg = 0 ) : string|undefined {
    const index = DimOffset( this.dim, coord )
    return this.isText && index >= 0 && index < this.data.length ? this.data[ index ] : undefined
  }

  writeImageData( imageData:ImageDataArg, options?:any ) {
    const { resize = true, setStorage = true } = options || {}
    const { width = 1, height = 1, data, channels = 4, depth = 8 } = imageData

    if ( resize || setStorage ) {
      this.resize( { dim: [ channels, width, height ], storage: setStorage ? StorageFromDepth( depth ) : undefined } )
    }

    if ( !data || !isObject( data ) ) {
      throw new Error( "Matrix.writeImageData: invalid imageData" )
    }

    for( let y = 0; y < height; y++ ) {
      for( let x = 0; x < width; x++ ) {
        for ( let c = 0; c < channels; c++ ) {
          const readIndex = ( y * width + x ) * channels + c
          const value = fromNormDepth( data[ readIndex ], depth )
          this.write( value, [ c, x, y ] )
        }
      }
    }
  }

  saveImageData( imageData?:ImageDataArg, options:SaveImageDataOptions = {} ) : ImageData {
    return SaveImageData( this, imageData, options )
  }


  read( coord:VecArg = 0, value:ggggxReadVecArg = -1 ) {
    const { dim, data, storage } = this
    let index = DimOffset( dim, coord )

    if ( index == -1 || this.isText ) return value
    if ( isNumber( value ) ) {
      if ( index >= 0 && index < data.length ) {
        const norm = data[ index ]
        value = StorageNormValue( storage, norm )
      }
    } else if ( isArray( value ) ) {
      for ( let i = 0; i < value.length; i++ ) {
        if ( index >= 0 && index < data.length ) {
          const norm = data[ index ]
          value[i] = StorageNormValue( storage, norm )
          index ++
        }
      }
    } else if ( value && isObject( value ) ) {
      const keys = Object.keys( value )
      for ( const i in keys ) {
        const key = keys[i]
        if ( index >= 0 && index < data.length ) {
          const norm = data[ index ]
          const val = StorageNormValue( storage, norm )
          value[key] = val
          index ++
        }
      }
    }

    return value
  }

  readNumber( coord:VecArg = 0, defaultValue:number = -1 ) {
    const value = this.read( coord, defaultValue )
    return isNumber( value ) ? value : defaultValue
  }

  readIndex( index:number, defaultValue:number = -1 ) {
    const { size } = this
    if ( index < 0 || index >= size || this.isText ) return defaultValue
    const { data, storage } = this
    // NaN is a value a cell can hold (0/0), not a missing one.
    const value = StorageNormValue( storage, data[ index ] )
    return isNumber( value ) ? value : defaultValue
  }
}


function fromNormDepth( val:number = 0, depth:number = 8 ) {
  switch( depth ) {
    case 8: return val / 255
  }

  return val
}



export function describeMatrix( buffer:Matrix ) {
  const { storage, dim } = buffer
  const { name } = storage
  return `${name}(${dim.toString()})`
}