import { EnumDomainKind, EnumValue, enumDomain } from "../ggg/EnumRepository"
import NamedList from "../ggg/NamedList"

export enum GGGAXEnumGroupIndex {
  Side = 22,
}

export enum Side {
  Left = "left",
  Right = "right",
  Center = "center",
}

export const SideList = new NamedList<EnumValue>( [
  { index: 0, name: Side.Left, description: "Text on the left, padding after it." },
  { index: 1, name: Side.Right, description: "Text on the right, padding before it." },
  { index: 2, name: Side.Center, description: "Padding on both sides; an odd one goes after." },
] )

export const SideDomain = enumDomain(
  GGGAXEnumGroupIndex.Side,
  "gggax.side",
  EnumDomainKind.Enum,
  SideList,
  "Which side of its place A42 puts a text on.",
)
