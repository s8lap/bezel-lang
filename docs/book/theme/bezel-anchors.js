// Forward a link whose anchor is on another page of the same document.
//
// scripts/build_book.py splits the documents into pages and writes
// anchors.json (anchor -> page) beside them. An older link, such as
// 29-28-resource-management.html#sec-pending-tasks, opens the page that used
// to hold the anchor; this sends the reader on to the page that holds it now.
(function () {
    function forward() {
        var id = decodeURIComponent(location.hash.slice(1));
        if (!id || document.getElementById(id)) { return; }
        fetch('anchors.json').then(function (r) {
            return r.ok ? r.json() : {};
        }).then(function (pages) {
            if (Object.prototype.hasOwnProperty.call(pages, id)) {
                location.replace(pages[id] + '.html#' + encodeURIComponent(id));
            }
        }).catch(function () { /* no map here: stay on the page */ });
    }
    window.addEventListener('DOMContentLoaded', forward);
    window.addEventListener('hashchange', forward);
})();
