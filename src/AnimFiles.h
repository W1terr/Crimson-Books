#pragma once

// The animation files, Data\SKSE\Plugins\CrimsonBooks\Animations\*.glb, into Clips. They are glTF 2: Blender imports them
// (File > Import > glTF 2.0), a changed animation goes back with File > Export > glTF 2.0 under the same name.
namespace AnimFiles
{
	// Reads all of them; false (what's wrong is in the log and in Problem()): books are read the game's own way then, unless
	// they were read before: those stay.
	bool        Load(const std::filesystem::path& a_folder);
	bool        Ready();
	std::string Problem();
}
