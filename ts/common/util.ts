
export function isString( token:any ) : token is string {  
  return typeof token === "string"
}

export function isObject( token:any ) : token is object {
  return typeof token === "object" && token !== null
}

export function isArray( token:any ) : token is any[] {
  return Array.isArray( token )
}

export function isNumber( token:any ) : token is number {
  return typeof token === "number"
}

export function isRealNumber( token:any ) : token is number {
  return isNumber( token ) && !isNaN( token )
}

export function toInt( token:any ) : number {
  // parseInt reads a number through its text: 1e21 as 1, 1e-7 as 1.
  if ( typeof token === "number" ) return Math.trunc( token ) || 0
  return parseInt( token )
}

export function toString( token:any ) : string {
  return token ? token.toString() : ""
}

export function isBoolean( token:any ) : token is boolean {
  return typeof token === "boolean"
}

export function isDefined( token:any ) : boolean {
  return token !== undefined
}

export function isUndefined( token:any ) : boolean {
  return token === undefined
}

// Bytes a string takes as UTF-8, the measure of text in both engines.
export function utf8Length( text:string ) : number {
  let bytes = text.length
  for ( let i = 0; i < text.length; i++ ) {
    const unit = text.charCodeAt( i )
    if ( unit < 0x80 ) continue
    // Two units of a surrogate pair make one character of four bytes.
    bytes += unit < 0x800 || ( unit >= 0xD800 && unit < 0xE000 ) ? 1 : 2
  }
  return bytes
}

export function isFunction( token:any ) : token is ( ...args:any[] ) => any {
  return typeof token === "function"
}