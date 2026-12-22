# Theme files

This document gives the format of the theme files and tells how the app uses them.

## Where the app finds themes

- The built-in themes are in `resources/themes`: `purple.json`, `dark.json`, `light.json`, `mc7.json` and `mcxp.json`.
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
| `xbox` | An object of settings for the Xbox and Windows app (twinlead-xbox). Both apps ignore its contents, but it must be an object. Thus one theme file can work in the two apps. |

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

The keys below are effects. Each effect is off when its color is clear, and clear is the default. The built-in themes do not have to give them.

| Key | Effect |
| --- | --- |
| `channel_cell_end` | The channel cells change from `channel_cell` at the left to this color at the right. |
| `program_now_end`, `program_later_end`, `program_focused_end` | The program cells change from their color at the top to this color at the bottom. |
| `cell_highlight` | A line of light at the top of the program cells that do not have the focus. The color is at the top edge, half of its alpha is at 5% of the height, and it is clear at 8%. |
| `focus_rim` | A 2.67-unit edge on the focused cell, in place of the cell edge. The corners use `focus_radius`. |
| `focus_inner_edge` | A 4-unit edge inside the focus rim. The app draws it only with a `focus_rim`. |
| `edge_point_tint` | The area next to the point of a cell, with `"edge_marks": "points"`. |
| `text_shadow` | A soft shadow under the light text of the guide: the titles, the channel numbers and names, the tabs and the clock. Text is light when its red, green and blue add up to 540 or more. Dark text gets no shadow. |
| `hd_badge`, `hd_badge_text` | The plate and the text of the HD badge, with `"hd_badges": true`. These two have default values: a light blue plate with dark blue text. |
| `details_frame` | A 5-unit frame on the picture, with `"details_style": "classic"`. |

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
| `focus_radius` | `corner_radius` | 0 to 40 | The radius of the corners of the focused cell, with a `focus_rim`. |
| `text_shadow_blur` | 4 | 0 to 20 | The blur of the text shadow. |
| `text_shadow_offset` | 0.67 | -10 to 10 | The distance of the text shadow below the text. |

### Backdrop keys

Without `backdrop`, the screens use the `background` color. The backdrop values start from the `background` color, so a file can give only a glow.

| Key | Default | Use |
| --- | --- | --- |
| `top`, `bottom` | `background` | A gradient from the top to the bottom of the screen. |
| `glow` | clear | The color at the center of a radial glow. It fades to clear at the edge. |
| `glow_x`, `glow_y` | 0.5, 0 | The center of the glow, as a fraction of the width and the height. 0 to 1. |
| `glow_radius` | 0.6 | The radius of the glow, as a fraction of the width. 0 to 2. |
| `glow_height` | 0 | The vertical radius of the glow, as a fraction of the height. 0 to 2. With 0, the glow is a circle. Otherwise it is an oval. |

These keys make a more detailed backdrop. All of them are optional.

| Key | Values |
| --- | --- |
| `gradient` | `{"from": [x, y], "to": [x, y], "stops": [{"at": 0, "color": "#..."}, ...]}`. A gradient with two or more stops along a line. The points are fractions of the width and the height, from -1 to 2. The `at` values go from 0 to 1 and must go up. A `gradient` replaces `top` and `bottom`. |
| `glows` | A list of `{"color", "center": [x, y], "size": [w, h], "drift": {"to": [x, y], "seconds": n}}`. Each glow is an oval of light. The color is at the center, half of its alpha is at 45% of the radius, and it is clear at the edge. `center` and `size` are fractions of the screen. With `drift`, the center moves to `to` in `seconds` and back again, slowly at each end. `drift` is optional. |
| `vignette` | `{"center": [x, y], "radius": [x, y], "start": 0.55, "color": "#..."}`. A shadow at the edges of the screen. It is clear inside `start` times the radius and has the full color at the radius. The radius is a fraction of the width and the height. |
| `watermark` | `{"text", "size", "color", "offset": [x, y]}`. Large, faint text on the backdrop, behind the glows. The size and the offset from the top left corner are in Borealis units (1280 x 720). The app uses its own font. |

The app draws the backdrop in this order: the gradient, the watermark, the glows, the single `glow`, then the vignette.

Dialogs and menus use the `background` color, because Borealis draws them.

### Layout keys

| Key | Default | Values |
| --- | --- | --- |
| `details` | `"top"` | `"top"` or `"bottom"`: the program details above or below the grid. |
| `details_image` | `true` | `false` hides the program image in the details. |
| `channel_cell` | `"logo"` | `"logo"`: the logo or the name, and the number on the right. `"number_name"`: the number on the left and the name on the right. |
| `focus` | `"fill"` | `"fill"`: the focused color only. `"glossy"`: a sheen and the `focus_border` edge. The sheen is a light wash on the left, a band at the top, and a brighter oval near the top left. It keeps its size on wide cells. A focused program is also a little larger than its cell, on top of the cells next to it. |
| `edge_marks` | `"glyphs"` | The marks on airings that start before or end after the time on the screen. `"glyphs"`: small arrows. `"points"`: the end of the cell is an arrow, and the `edge_point_tint` fills the area next to it. The cell must be more than 40 units wide for a point. `"none"`: no marks. |
| `edge_arrows` | `true` | The first name of `edge_marks`. `true` is `"glyphs"`, and `false` is `"none"`. |
| `title_align` | `"left"` | `"left"` or `"center"`: the titles in the program cells. A title that is too long for the cell starts at the left. |
| `strong_titles` | `false` | `true`: bold program titles. The title of the focused cell is always bold. |
| `fade_titles` | `false` | `true`: a title that is too long fades out over its last 43 units, in place of "...". |
| `hd_badges` | `false` | `true`: an "HD" badge at the right of the program cells that have an HD tag and are more than 147 units wide. |
| `channel_name_column` | `false` | With `"channel_cell": "number_name"`: the number at the left, and the name in bold in a column 69 units after it. The two have a text shadow. |
| `channel_cell_border` | `true` | `false`: the channel cells have no `cell_border`. The program cells keep it. |
| `corner_date` | `false` | `true`: the date of the time line above the channels, when no filter is on. With a filter, the filter name shows there. |
| `tab_style` | `"standard"` | The names of the screens in the `"tabs"` header. `"standard"`: small bold names. `"thin"`: large lowercase names. `"caps"`: capital letters, and the current screen larger. |
| `details_style` | `"standard"` | `"classic"`, with the details image: a 4:3 picture with the `details_frame` and the channel number. The picture starts 27 units into the margin of the screen. The text starts above the program cells: the title, then the description, then the time line. |
| `progress_bars` | `true` | A line at the bottom of each airing that is on now. The line shows how much of the airing has passed. |
| `header` | `"none"` | `"tabs"`: a header above On Now, the guide, the library and the settings with the logo, the tabs and a clock. The tabs are On Now, the guide, the library and the settings, and the current screen is the selected tab. L and R change the tab. The tabs do not take the focus. The bottom bar of these screens then shows no clock. |
| `filter` | `"corner"` | `"corner"`: the filter name above the channels. `"side"`: the filter name in a vertical tab on the left of the grid, and the date above the channels. |
| `preview` | `"none"` | `"corner"`: live TV continues on the left of the program details when the player closes. It replaces the program image and has its size. Without `details_image`, it is 284 x 160 units, and the text moves to the right of it. `"none"`: live TV stops when the player closes. See [video-preview.md](video-preview.md). |

With `"details": "bottom"`, the grid puts the space that no full row fits in above the times. Thus the details are directly below the last row.

## Errors

The core library reads the files (`core/src/theme.cpp`). It gives an error for bad JSON, an unknown key, a bad value, or an `extends` with no built-in theme.

- In the theme menu, a file with an error shows "(error)" after its name. When a person selects it, the app shows the error.
- When the theme in `config.json` has an error at start, the app uses Dark and shows the error.

## Scope

The theme files change the colors and the backdrop of all screens, and the sizes and the arrangement of the guide. The player panels always stay dark, because they show on the video.

These items are not in the format yet:

- A background image.
- A font file. Borealis keeps the font of all labels from the start, so a theme font needs a change to Borealis.
- The style of the button hints at the bottom of the screen. Borealis draws them.
