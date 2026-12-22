//
// Shrink a failing program: drop lines, then spans of characters, for as long
// as the same failure is still there.
//
export async function minimize( lines:string[], fails:( lines:string[] ) => Promise<boolean>, budget = 400 ):Promise<string[]> {
  let left = budget
  const attempt = async ( next:string[] ) => left-- > 0 && await fails( next )

  for ( let size = Math.ceil( lines.length / 2 ); size >= 1; ) {
    let removed = false
    for ( let at = 0; at < lines.length; ) {
      const next = [ ...lines.slice( 0, at ), ...lines.slice( at + size ) ]
      if ( await attempt( next ) ) { lines = next; removed = true }
      else at += size
    }
    if ( size === 1 && !removed ) break
    size = Math.max( 1, Math.floor( size / 2 ) )
    if ( left <= 0 ) break
  }

  for ( let row = 0; row < lines.length; row++ ) {
    for ( let size = Math.ceil( lines[row].length / 2 ); size >= 1; size = size === 1 ? 0 : Math.floor( size / 2 ) ) {
      for ( let at = 0; at < lines[row].length; ) {
        const line = lines[row].slice( 0, at ) + lines[row].slice( at + size )
        const next = [ ...lines.slice( 0, row ), line, ...lines.slice( row + 1 ) ]
        if ( line && await attempt( next ) ) lines = next
        else at += size
      }
    }
  }
  return lines
}
