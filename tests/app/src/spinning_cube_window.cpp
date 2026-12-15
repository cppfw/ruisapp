#include "spinning_cube_window.hpp"

#include <ruis/widget/label/image.hpp>
#include <ruis/widget/label/text.hpp>
#include <ruis/widget/proxy/click_proxy.hpp>

#include "cube_widget.hpp"
#include "style.hpp"

using namespace std::string_literals;
using namespace std::string_view_literals;

using namespace ruis::length_literals;

namespace m {
using namespace ::make;
} // namespace m

utki::shared_ref<ruis::window> make_spinning_cube_window(
	const utki::shared_ref<ruis::context>& c, //
	ruis::vec2_length pos
)
{
	// A label which shows the current fps / ups of the cube.
	auto fps_label = m::text(
		c,
		{.layout_params{.dims{ruis::dim::min, ruis::dim::min}},
		 .widget{.id = "cube_fps_label"s},
		 .params{.text_string{// NOLINTNEXTLINE(cppcoreguidelines-avoid-magic-numbers)
							  .color = 0xffffffff
		 }}},
		U"fps = 0  ups = 0"s
	);

	// The fps / ups HUD chip in the top left corner of the window, with a dim background.
	auto fps_hud = m::container(
		c,
		{
			.layout_params{.dims{ruis::dim::min, ruis::dim::min}, .align{ruis::align::front, ruis::align::front}},
			.widget{.id = "cube_fps_hud"s},
			.params{.layout = ruis::layout::pile}
    },
		{m::rectangle(
			 c,
			 {
				 .layout_params{.dims{ruis::dim::fill, ruis::dim::fill}},
				 .params{.specific{// NOLINTNEXTLINE(cppcoreguidelines-avoid-magic-numbers)
								   .fill_color = 0x80000000
				 }},
			 }
		 ),
		 fps_label}
	);

	// clang-format off
    return m::window(c,
        {
            .widget{
                .rectangle{
                    {
                        pos.x().get(c.get()),
                        pos.y().get(c.get())
                    },
                    {
                        ruis::length::make_pp(300).get(c.get()),
                        ruis::length::make_pp(200).get(c.get())
                    }
                }
            },
            .params{
                .layout = ruis::layout::pile
            },
            .title = U"Spinning cube"s
        },
        {
            m::rectangle(c,
                {
                    .layout_params{
                        .dims{ruis::dim::fill, ruis::dim::fill}
                    },
                    .widget{
                        .id = "cube_bg_color"s
                    }
                }
            ),
            m::image(c,
                {
                    .params{
                        .specific{
                            .source = c.get().loader().load<ruis::res::image>("img_lattice"sv)
                        }
                    }
                }
            ),
            m::click_proxy(c,
                {
                    .layout_params{
                        .dims{ruis::dim::fill, ruis::dim::fill}
                    },
                    .widget{
                        .id = "cube_click_proxy"s
                    }
                }
            ),
            m::cube_widget(c,
                {
                    .layout_params{
                        .dims{ruis::dim::max, ruis::dim::max}
                    },
                    .widget{
                        .id = "cube_widget"s,
                        .cache = true,
                        .depth = true
                    },
                    .fps_label = utki::make_weak(fps_label)
                }
            ),
            fps_hud
        }
    );
	// clang-format on
}
