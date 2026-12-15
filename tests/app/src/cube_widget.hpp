#pragma once

#include <memory>

#include <ruis/res/texture_2d.hpp>
#include <ruis/updateable.hpp>
#include <ruis/widget/label/text.hpp>
#include <ruis/widget/widget.hpp>

class cube_widget : public ruis::widget, public ruis::updateable
{
	std::shared_ptr<const ruis::res::texture_2d> tex;

	ruis::quat rot = ruis::quat().set_identity();

	// Optional label which shows the current fps / ups, updated once per second.
	std::weak_ptr<ruis::text> fps_label;

public:
	std::shared_ptr<ruis::render::vertex_array> cubeVAO;

	struct all_parameters {
		ruis::layout_parameters layout_params;
		ruis::widget::parameters widget;
		std::weak_ptr<ruis::text> fps_label;
	};

	cube_widget(
		const utki::shared_ref<ruis::context>& context, //
		all_parameters params
	);

	mutable unsigned fps = 0;
	unsigned ups = 0;
	uint32_t sec_counter = 0;

	void update(uint32_t dt) override;

	void render(const ruis::mat4& matrix) const override;
};

namespace make {
inline utki::shared_ref<::cube_widget> cube_widget(
	const utki::shared_ref<ruis::context>& context,
	::cube_widget::all_parameters params
)
{
	return utki::make_shared<::cube_widget>(context, std::move(params));
}
} // namespace make
