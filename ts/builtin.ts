import DocCommands from "./gggdx/DocCommands"
import { GXCommands } from "./ggggx/GXCommands"
import PrintCommands from "./gggpx/PrintCommands"
import gggtxCommands from "./gggtx/gggtxCommands"
import gggsxCommands from "./gggsx/gggsxCommands"
import gggaxCommands from "./gggax/gggaxCommands"

export const BuiltinCommands = {
  ...DocCommands,
  ...GXCommands,
  ...gggtxCommands,
  ...gggsxCommands,
  ...gggaxCommands,
  ...PrintCommands,
}

export default BuiltinCommands
