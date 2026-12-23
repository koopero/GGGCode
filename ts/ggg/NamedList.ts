import { isArray, isNumber, isString } from "../common/util"

export type NamedListItem = {
  name?: string,
  index?: number,
}

export function toNamedListKey( key:string|number|{ index?:number, name?:string} ) {

  if ( isString( key ) ) {
    key = { name: key }
  } else if ( isNumber( key ) ) {
    key = { index: key }
  }

  const { index = -1, name = "" } = key as { index?:number, name?:string }

  return { index, name }
}

export function toKeyDescription( key:string|number|{ index?:number, name?:string} ) {
  const { index = -1, name = "" } = toNamedListKey( key )

  let result = ""
  result += index.toString()
  if ( name ) {
    result += "|"
    result += `"${name}"`
  }

  return result
}

export default class NamedList<T extends NamedListItem> {
  // No prototype: a name like "constructor" or "__proto__" is only a name here,
  // never one of JavaScript's own properties.
  named: { [key:string]:T } = Object.create( null )
  list: T[] = []
  constructor( item?:{ [key:string]:T }|T[] ) {
    if ( isArray( item ) ) {
      (item as any[]).map( ( item ) => {
        this.add( item )
      } )
    } else if ( item as { [key:string]:T } ) {
      for ( const key in item ) {
        this.add( item[key], key )
      }
    }
  }

  add( item:T, key?:string|number|{ index?:number, name?:string} ) {
    const { named, list } = this
    
    const keyedItem = toNamedListKey( key || item )
    let { index = -1 } = keyedItem
    const { name = "" } = keyedItem


    // -1 remains the historical "unassigned" sentinel. Other negative
    // indexes are real wire values (for example gggdx result records).
    if ( index === -1 || isNaN( index ) )
      index = list.length

    item.index = index
    item.name = item.name || name
    list[index] = item
    // An item with no name is found by index only.
    if ( item.name ) named[item.name] = item

    return item
  }

  // Take out every item `gone` answers true for. The rest keep their order and
  // move up into the free indexes.
  removeIf( gone:( item:T ) => boolean ) {
    const { named, list } = this
    for ( const key in named ) if ( gone( named[key] ) ) delete named[key]
    for ( let index = list.length - 1; index >= 0; index-- ) {
      if ( list[index] && gone( list[index] ) ) list.splice( index, 1 )
    }
    list.forEach( ( item, index ) => { item.index = index } )
  }

  setItemName( item:T, name:string ) {
    const { named, list } = this
    for ( const key in named ) {
      if ( named[key] === item ) {
        delete named[key]
        break
      }
    }
    
    if ( name ) named[name] = item
    item.name = name
    return item
  }

  get( key:string|number|null = null ) {
    const { named, list } = this
    if ( key === null ) {
      return list[0]
    }

    if ( isString( key ) ) {
      // Name match wins; a numeric string falls back to an index lookup; an
      // unknown name returns undefined (NOT list[0] — that silent fallback was
      // a footgun that resolved unknown registers/procedures to index 0).
      if ( key in named ) return named[key]
      return /^-?\d+$/.test( key ) ? list[Number( key )] : undefined
    }

    if ( isNumber( key ) ) {
      // Part of an index is no index: 0.5 is 0, as in C++.
      return list[Math.trunc( key )]
    }

    return undefined
  }

  values() {
    // Array iteration skips named properties such as list[-40]. Object.values
    // includes both ordinary array slots and explicitly negative indexes.
    return Object.values( this.list ).filter( Boolean ) as T[]
  }

  eachPair( callback:( item:T, key:string ) => any ) {
    for ( const item of this.values() ) {
      const { name, index = -1 } = item
      let key = ""
      if ( !isNaN( index ) ) {
        key = index.toString()
      }

      if ( name ) {
        if ( key ) key += "|"
        key += `"${name}"`
      }
      callback( item, key )
    }
  }
}
