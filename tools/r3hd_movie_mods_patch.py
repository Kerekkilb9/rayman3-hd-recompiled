"""Replay after the M36 patch at the same pin: a mod may play another movie in place of one of the game's.

`tools/m33_mod_overlay.h` gained the plan records `movie` and `movie-file` (written by tools/r3hd_mods.py for `movie`
overrides). One site, gated by m33mods::Enabled() (R3HD_MODS_PLAN) and a no-op unless the active plan names that very
file: HostPathEntry::Create gives the entry the path and size of the mod's movie, so opening, reading and the size the
guest is told all follow. The guest still sees the game's own file name. The header is installed again here, so that
this script also updates an SDK tree that was patched before.

Host-only: no generated code, no guest patch, no file written.
"""
from m8_runtime_patch import patch_once
from m16_runtime_patch import install

if __name__ == '__main__':
    install('m33_mod_overlay.h')
    patch_once('src/filesystem/devices/host_path_entry.cpp', [
        ('    if (m33mods::Enabled()) entry->size_ = m33mods::GuestSize(full_path, entry->size_, &M36Log);\n',
         '    if (m33mods::Enabled()) entry->size_ = m33mods::GuestSize(full_path, entry->size_, &M36Log);\n'
         '    // The movie of a mod in place of the game\'s own, see tools/r3hd_movie_mods_patch.py.\n'
         '    if (m33mods::Enabled()) m33mods::MovieFile(full_path, &entry->host_path_, &entry->size_, &M36Log);\n'),
    ])
