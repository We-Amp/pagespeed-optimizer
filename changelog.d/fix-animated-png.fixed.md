Fixed: an animated PNG is now served as it is. It was converted to WebP, AVIF or a smaller PNG as if it were a
still image, so visitors saw one picture, sometimes one that is not part of the animation. A still copy made by an
earlier version stays in the cache after the upgrade: purge the URLs of animated PNGs, or the whole cache.
