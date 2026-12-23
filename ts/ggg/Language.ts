import NamedList from "./NamedList"
import type { ArgumentKind, EnumDomain } from "./EnumRepository"

export enum GGG {
  Data = "A",
  Command = "B",
  Code = "C",
  Argument = "U",
  End = "\n",
  Skip = "?",
  EndArgument = " ",
  Comment = ";",
  Failure = "F",
  Value = "V",
  Size = "S",
  Offset = "P",
  Repeat = "G",
  Zero = "0",
  Number = "+",
  EncodedOne = "K",
  Operator = "Q",
  Alias = "L",
  StringToEOL = "`",
  Dimension = "D",
  Encoding = "E",
  Storage = "T",
  Quote = "\"",
  Comma = ",",
  Period = ".",
  Register = "R",
  Reference = "$",
  Range = ":",
  Uninclusive = ">",
  Multiplier = "*",
  Count = "/",
  Okay = "O",
  Escape = "\\",
  Subscript = "[",
  SubscriptEnd = "]",
  NextAxis = "|",
  At = "@",
  Target = "W",
  Transform = "M",
  Status = "H",
  // gggsx: a stream's rate in values per second (S30 J, reported by S8). J is
  // free as an arg glyph -- it appears only as the 0J hex-list value prefix.
  Rate = "J",
}

export type EncodingName = string

export enum UnitaryNames {
  Zero = "Z",
  One = "K",
  MinusOne = "N",
  Pi = "π",
  TwoPi = "τ",
  GoldenRatio = "φ",
  EulerMascheroni = "γ",
  Infinity = "∞",
  NotANumber = "∅",
}

export enum HexEncodings {
  HexNumber = "X",
  HexList1 = "I",
  HexList2 = "G",
  HexNorm1 = "J",
  HexNorm2 = "H",
}

export const UnitaryValues = {
  [UnitaryNames.Zero]: 0,
  [UnitaryNames.One]: 1,
  [UnitaryNames.MinusOne]: -1,
  [UnitaryNames.Pi]: Math.PI,
  [UnitaryNames.TwoPi]: Math.PI * 2,
  [UnitaryNames.GoldenRatio]: (1 + Math.sqrt(5)) / 2,
  [UnitaryNames.EulerMascheroni]: 0.5772156649,
  [UnitaryNames.Infinity]: Infinity,
  [UnitaryNames.NotANumber]: NaN,
}


export enum Hooks {
  Stack = "hookStack",
  Command = "hookCommand",
  Code = "hookCode",
  Value = "hookValue",
  EndArg = "hookEndArg",
  End = "hookEnd",
}

// Decision returned by a control frame's Stack hook once a command is
// formalized (its name is known). Run dispatches normally; Capture appends the
// line's raw source to the frame body without dispatching; Skip consumes and
// discards the line; Error emits a failure return and consumes the line. A frame that returns
// nothing is treated as Run. Mirrored hand-written in C++ (CommandDecision).
export enum CommandDecision {
  Run = "run",
  Capture = "capture",
  Skip = "skip",
  Error = "error",
}

// Failure codes carried by an F<code> arg on a return line (O<id> F<code> ; why).
// The presence of the F arg signals failure; this code classifies the reason.
// Shared with C++ via buildCxxDefs (autogen.h ggg::GGGFail). Extensible.
export enum GGGFail {
  CommandNotFound = 1,
  QueueOverflow = 2,
  LoopOverflow = 3,
  StackError = 4,
  BufferNotFound = 5,
  ProcedureNotFound = 6,
  BadOperator = 7,
  BlitFailed = 8,
  // A program, line, value stream or buffer went past one of the machine's
  // limits; the run stops there.
  LimitExceeded = 9,
  // A T21 jump named a label its block does not have.
  LabelNotFound = 10,
  // A command broke while running (in TypeScript, one of its hooks threw):
  // that line fails and the run goes on with the next.
  CommandFailed = 11,
  // R named no stream (gggsx).
  StreamNotFound = 12,
  // A stream push did not fit, or the stream has ended (gggsx).
  StreamOverflow = 13,
}

export type CommandArgDescribed = {
  description?: string,
  required?: boolean,
  type?: ArgType,
  kind?: ArgumentKind,
  domain?: EnumDomain,
  format?: string,
  // Legacy inline options. New protocol-visible vocabularies should use a
  // named `domain`, which D1/D4 reference and D1/D5 enumerate once.
  options?: NamedList<any>,
}

export type ResponseDescribed = string | {
  description?: string,
}

export type CommandExample = {
  source:string,
  description?:string,
}

// One self-contained UI control definition. gggdx transports these objects as
// opaque JSON through D6/D-60; the object schema is intentionally owned
// elsewhere.
export type ControlDescription = Record<string, unknown>

export type CommandDescribed = Described & {
  name?:string 
  description?: string,
  // Command-relative source snippets. The owning command supplies the context,
  // so an example may be as small as one argument (for example `GK`).
  examples?: CommandExample[],
  controls?: ControlDescription[],
  args?: { [key:string]: CommandArgDescribed },
  responds?: { [key:string]: ResponseDescribed },
  // Result records are message schemas too. They are not executable commands,
  // but D1/D4 list them through the same metadata model.
  records?: { [key:string]: CommandDescribed },
  // Domains used by records even when no executable argument references them.
  domains?: EnumDomain[],
}

export type Command = CommandDescribed & {
  // Set when the hooks keep the line's values until its end rather than using
  // each as it comes, so that they count against limits.maxMemory.
  keepsValues?: boolean
  [Hooks.Stack]?: HookCallback
  [Hooks.Command]?: HookCallback
  [Hooks.Code]?: HookCallback
  [Hooks.Value]?: HookCallback
  [Hooks.EndArg]?: HookCallback
  [Hooks.End]?: HookCallback
}



// Any of the numeric components may instead hold a Reference ($m[0|$x],
// $r[$i:2], V0:$n); Solve expands those to plain numbers first.
export type RangeAxis = {
  start:number
  end:number
  step:number
  count:number
  multiplier:number
  inclusive:boolean
  // True when the axis was written with a trailing range symbol and no end
  // ("1:", "1>") -- an OPEN range, which runs to the dimension it is resolved
  // against. Distinguishes those from a lone axis value ("1" in "1|2|3"), which
  // parses identically otherwise and must stay a single point.
  open?:boolean
  // True when a slot was given as NaN ("∅:5", or a reference to a NaN cell),
  // where a plain NaN means left blank. The axis is then one NaN.
  notANumber?:boolean
}

export type RangeAxes = {
  axes:RangeAxis[]
}

export type Numeric = number | RangeAxes | RangeAxis

export type Reference = {
  register: string,
  subscript: Numeric[],
  // Offset reference ($x@[...]): yield the flat OFFSETS computed from the
  // subscript coordinates against the register's dimensions/strides, instead of
  // reading the values at those positions.
  offset?: boolean,
}

export type ValueWithEncoding = {
  value: number | string,
  encoding: EncodingName,
}

export type Primitive = boolean | string | Numeric | ValueWithEncoding | Reference

export type Described = {
  description?: string,
}

export type Token = {
  code?:string
  index?:number
  row?:number
  col?:number
  len?:number
  encoding?: EncodingName,
  comment?:string
  command?:string
  args?:Token[]
  data?:Primitive|Primitive[]
  source?:string
  eol?:boolean   // a complete output line; Format terminates it with a newline
}

export type ParseOptions = {
  lineSizeMax?:number
  keepEncoding?:boolean
  keepComments?:boolean
}

export type TokenArg = string | Token


export type HookArgs = {
  machine?:any,
  command:string,
  state:{ [key:string]:any },
  code?:string,
  value?:number|string,
  arg?:TokenArg,
  frame?:any,
}

type HookCallback = ( arg:HookArgs ) => Promise<any> | CommandDecision | void
export type Commands = { [key:string]:Command }
export enum CommandConvention {
  List = 1,
  Describe = 8,
  Init = 30,
  Write = 20,
  Read = 10,
  ReadResponse = -CommandConvention.Read,
  ListResponse = -CommandConvention.List,
  // 15 was `Output`, which nothing used; gggsx's drain took the number.
  Drain = 15,
  Watch = 25,
  Blit = 40,
  Convolve = 41,
  Map = 42,
  Display = 13,
  DisplayResponse = -CommandConvention.Display,
}


export function CasedString( str:string ) {
  return str.toUpperCase()
}

export type Dimensions = number[]
export type DimArg = number | number[]
export type VecArg = number | number[]

export enum ArgType {
  Number = "number",
  String = "string",
  Any = "any",
}
