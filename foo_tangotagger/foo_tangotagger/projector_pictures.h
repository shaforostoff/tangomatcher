#pragma once

#include <string>

#include "server.h"

namespace tangoprojector
{
	//! The orchestra's picture, or the one named "default", or null. From the
	//! component itself, or from the first of these folders that exists,
	//! depending on TANGOPROJECTOR_PICTURES in CMake:
	//!   1. `folder`, the one set in the preferences
	//!   2. tango-pictures in the foobar2000 profile folder
	//!   3. TangoTagger in the user's Pictures
	picture_ptr orchestra_picture(const std::string & orchestra, const std::string & folder);

	//! Where the pictures could be put, when they are to come from a folder and
	//! there is none; else empty.
	std::string missing_picture_folder(const std::string & folder);
}
