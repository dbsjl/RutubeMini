            enqueue(videoIdentity(card), url);
        }
    } else if (screen() == Screen::Mine) {
        const size_t total = history_.size() + later_.size();
        for (size_t i = first; i < total && i < first + (preferences_.metro() ? kPageSize : 2); ++i) {
            const auto &card = i < history_.size() ? history_[i] : later_[i - history_.size()];
            enqueue(card.bvid, normalizePicture(card.picture, true));
        }
    } else if (hasBrowse()) {
        if (browseState().page.request.kind == BrowseKind::Image) {