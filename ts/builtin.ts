import DocCommands from "./gggdx/DocCommands"
import { GXCommands } from "./ggggx/GXCommands"
import PrintCommands from "./gggpx/PrintCommands"
import gggtxCommands from "./gggtx/gggtxCommands"
import gggsxCommands from "./gggsx/gggsxCommands"

export const BuiltinCommands = {
  ...DocCommands,
  ...GXCommands,
  ...gggtxCommands,
  ...gggsxCommands,
  ...PrintCommands,
}

export default BuiltinCommands
