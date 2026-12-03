/** Existing replay schema stays in original pixels even when bridge output is letterboxed. */
export function detectionRecord(frame, bbox, trackId, targetId, width, height) {
  return {
    frame_id: frame,
    capture_monotonic_ms: frame * 1000 / 30,
    image_width: width,
    image_height: height,
    target_id: targetId,
    detections: bbox ? [{bbox_xyxy: [...bbox], confidence: 1, track_id: trackId}] : [],
  };
}

export function downloadJsonl(anchor, rows, name) {
  if (anchor.dataset.url) URL.revokeObjectURL(anchor.dataset.url);
  const url = URL.createObjectURL(new Blob(
    rows.map(row => JSON.stringify(row) + '\n'), {type:'application/x-ndjson'}));
  anchor.href=url; anchor.download=name; anchor.dataset.url=url; anchor.hidden=false;
}
