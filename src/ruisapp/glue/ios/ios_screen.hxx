/*
ruisapp - ruis GUI adaptation layer

Copyright (C) 2016-2025  Ivan Gagis <igagis@gmail.com>

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program. If not, see <http://www.gnu.org/licenses/>.
*/

/* ================ LICENSE END ================ */

#pragma once

#include <stdexcept>

namespace {

// Returns the window scene of the application.
//
// [[UIScreen mainScreen] ...] is deprecated as of iOS 26.0: the screen must be obtained
// through the context, i.e. from the window scene (view.window.windowScene.screen).
// The ruisapp iOS glue creates a plain UIWindow that is not attached to any scene and the
// glue does not adopt the scene-based life cycle (no UIApplicationSceneManifest), but
// UIKit still creates a single implicit UIWindowScene for such apps, which can be found
// via UIApplication.connectedScenes (verified empirically: the implicit scene is already
// connected at the application:didFinishLaunchingWithOptions: time).
//
// The foreground-active scene is preferred, any other connected window scene with a
// screen is used as a fallback (e.g. the scene is ForegroundInactive during launch).
// Returns nil if no window scene with a screen is connected yet.
inline UIWindowScene* get_window_scene()
{
	UIWindowScene* ret = nil;

	for (UIScene* scene in [UIApplication sharedApplication].connectedScenes) {
		if (![scene isKindOfClass:[UIWindowScene class]]) {
			continue;
		}

		auto* window_scene = static_cast<UIWindowScene*>(scene);

		if (window_scene.screen == nil) {
			continue;
		}

		if (window_scene.activationState == UISceneActivationStateForegroundActive) {
			return window_scene;
		}

		if (ret == nil) {
			ret = window_scene;
		}
	}

	return ret;
}

// Returns the screen of the application, i.e. the screen of its window scene.
// Replaces the deprecated [[UIScreen mainScreen] ...].
// Throws std::runtime_error if no window scene with a screen is connected yet.
inline UIScreen* get_screen()
{
	auto* scene = get_window_scene();

	if (scene == nil) {
		throw std::runtime_error("ios: no window scene with a screen is connected, cannot determine the screen");
	}

	return scene.screen;
}

// Returns the display scale (number of pixels per point) of the screen the given window
// is on, or of the application's screen if the window is not set or has no screen.
inline float get_screen_scale(UIWindow* window)
{
	if ((window != nil) && (window.screen != nil)) {
		return window.screen.scale;
	}

	return get_screen().scale;
}

} // namespace