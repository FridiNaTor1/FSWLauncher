#pragma once
// The strip with the buttons over a battle drill's film (film_prompts.h): it covers the pictures of the console's controller
// in the film, on every copy at the same place of the picture.
namespace fswth {
class CDecoder;
}

namespace fswth::film_plate {

// Over the film's picture, before its subtitles; these make room
void Draw(CDecoder &film);

}  // namespace fswth::film_plate
