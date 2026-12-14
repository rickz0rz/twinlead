# Theme files

This document gives the format of the theme files and tells how the app uses them.

## Where the app finds themes

- The built-in themes are in `resources/themes`: `purple.json`, `dark.json`, `light.json` and `mediacenter7.json`.
- The themes of the user are in the `themes` folder next to `config.json`. On the Switch, this is `sdmc:/config/twinlead/themes/`. On macOS and Linux, it is `~/.config/twinlead/themes/`.
- The id of a theme is its file name without `.json`. The `theme` key of `config.json` holds the id.
- `system` is not a file. It selects `dark` or `light` from the system setting at start.
- A user file cannot use the id of a built-in theme or `system`. The app ignores that file and writes a warning to the log.

The app reads the folder each time the theme menu opens. It reads the theme file again each time a person selects the theme. Thus a theme author can change a file and see the change without a restart.

## Format

A theme file is a JSON object with these keys. All keys are optional.

| Key | Value |
| --- | --- |
| `name` | The text in the theme menu. Without a name, the menu shows the id. |
| `extends` | The id of a built-in theme. The values start from that theme. |
| `light` | `true` to use the light Borealis theme for dialogs and menus. |
| `colors` | An object of colors. See the color keys. |
| `guide` | An object of sizes for the guide grid. See the size keys. |
| `backdrop` | A gradient behind all screens. See the backdrop keys. |
| `layout` | The arrangement of the guide screen. See the layout keys. |
| `comment` | Text that the app ignores. |

Without `extends`, the values start from the Purple theme. An unknown key is an error, so that a spelling error does not go unseen.

### Color keys

Each color is `#RRGGBB` or `#RRGGBBAA`. The `AA` part is the alpha: `00` is clear and `FF` is opaque.

| Key | Use |
| --- | --- |
| `background` | The background of the screens. |
| `channel_cell`, `channel_cell_focused` | The channel cells of the guide. |
| `program_now`, `program_later`, `program_focused` | The program cells: on now, later, and with the focus. |
| `accent` | Progress bars, badges and the focus highlight. |
| `recording` | The mark of an airing that the server records. |
| `text`, `text_on_focused` | Text, and text on a focused cell. |
| `text_later` | The titles of the airings that are not on now. |
| `time_text` | The times above the grid. |
| `secondary_text`, `secondary_text_on_focused` | Less important text. |
| `text_on_accent` | Text on the accent and recording colors. |
| `chip`, `chip_new`, `chip_rating` | The labels in the program details. |
| `separator` | Lines between parts of a screen. |
| `primary_button`, `primary_button_text` | The main button of a dialog. |
| `cell_border` | The edge of the guide cells. The app draws it only when `border_width` is more than 0. |
| `focus_border` | The edge of the focused cell, with the `glossy` focus. |
| `channel_number_text`, `channel_name_text` | The channel numbers and names in the guide. The vertical filter tab uses the number color. |
| `details_text` | The description in the program details of the guide. |
| `logo_background` | The box behind a channel logo on the channel screen and in the player. |
| `menu_focus`, `menu_focus_text` | The focused row of menus and lists, and its text. When they are clear (`#00000000`), the app uses the Borealis color and the color that it picks for the theme. |

### Size keys

The sizes are in the units of Borealis, for a screen of 1280 x 720. A value out of range is an error.

| Key | Default | Range | Use |
| --- | --- | --- | --- |
| `row_height` | 62 | 30 to 200 | The height of a guide row. |
| `row_gap` | 6 | 0 to 40 | The space between rows. |
| `cell_gap` | 6 | 0 to 40 | The space between cells in a row. |
| `channel_width` | 200 | 100 to 600 | The width of the channel cells. |
| `corner_radius` | 4 | 0 to 40 | The radius of the cell corners. |
| `border_width` | 0 | 0 to 10 | The width of the cell edge. |
| `title_size` | 21 | 10 to 60 | The font size of the program titles. |
| `channel_number_size` | 22 | 10 to 60 | The font size of the channel numbers. |
| `time_size` | 20 | 10 to 60 | The font size of the times above the grid. |

### Backdrop keys

Without `backdrop`, the screens use the `background` color. The backdrop values start from the `background` color, so a file can give only a glow.

| Key | Default | Use |
| --- | --- | --- |
| `top`, `bottom` | `background` | A gradient from the top to the bottom of the screen. |
| `glow` | clear | The color at the center of a radial glow. It fades to clear at the edge. |
| `glow_x`, `glow_y` | 0.5, 0 | The center of the glow, as a fraction of the width and the height. 0 to 1. |
| `glow_radius` | 0.6 | The radius of the glow, as a fraction of the width. 0 to 2. |
| `glow_height` | 0 | The vertical radius of the glow, as a fraction of the height. 0 to 2. With 0, the glow is a circle. Otherwise it is an oval. |

Dialogs and menus use the `background` color, because Borealis draws them.

### Layout keys

| Key | Default | Values |
| --- | --- | --- |
| `details` | `"top"` | `"top"` or `"bottom"`: the program details above or below the grid. |
| `details_image` | `true` | `false` hides the program image in the details. |
| `channel_cell` | `"logo"` | `"logo"`: the logo or the name, and the number on the right. `"number_name"`: the number on the left and the name on the right. |
| `focus` | `"fill"` | `"fill"`: the focused color only. `"glossy"`: a sheen and the `focus_border` edge. The sheen is a light wash on the left, a band at the top, and a brighter oval near the top left. It keeps its size on wide cells. A focused program is also a little larger than its cell, on top of the cells next to it. |
| `edge_arrows` | `true` | Arrows on airings that start before or end after the time on the screen. |
| `progress_bars` | `true` | A line at the bottom of each airing that is on now. The line shows how much of the airing has passed. |
| `header` | `"none"` | `"tabs"`: a header above the guide with the logo, the names of the screens and a clock. The names show the screens that the guide opens with the - and + buttons. They do not take the focus. |
| `filter` | `"corner"` | `"corner"`: the filter name above the channels. `"side"`: the filter name in a vertical tab on the left of the grid, and the date above the channels. |

With `"details": "bottom"`, the grid puts the space that no full row fits in above the times. Thus the details are directly below the last row.

## Errors

The core library reads the files (`core/src/theme.cpp`). It gives an error for bad JSON, an unknown key, a bad value, or an `extends` with no built-in theme.

- In the theme menu, a file with an error shows "(error)" after its name. When a person selects it, the app shows the error.
- When the theme in `config.json` has an error at start, the app uses Purple and shows the error.

## Scope

The theme files change the colors and the backdrop of all screens, and the sizes and the arrangement of the guide. The player panels always stay dark, because they show on the video.

These items are not in the format yet:

- A background image.
- A font file. Borealis keeps the font of all labels from the start, so a theme font needs a change to Borealis.
- The style of the button hints at the bottom of the screen. Borealis draws them.
