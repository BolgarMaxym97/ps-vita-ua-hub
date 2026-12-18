import { fileUrl, type CatalogItem, type FileRef } from "./api";
import { checkPicture, checkWebPicture } from "./checkFiles";

export async function catalogPictures(api: string, current: CatalogItem) {
  const fetchPicture = async (ref: FileRef | null, kind: "icon" | "banner" | "web" | "shot") => {
    if (!ref) return null;
    const response = await fetch(fileUrl(api, ref));
    if (!response.ok) throw new Error("Картинка недоступна");
    const blob = await response.blob();
    const check = await (kind === "web" ? checkWebPicture(blob) : checkPicture(kind, blob));
    if (check.sha256 !== ref.sha256 || check.issues.some(i => i.level === "error")) throw new Error("Картинка не пройшла перевірку");
    return { ...check, blob, url: "" };
  };
  return Promise.all([
    fetchPicture(current.icon, "icon"),
    fetchPicture(current.banner, "banner"),
    fetchPicture(current.web_image, "web"),
    Promise.all(current.screenshots.map(async shot => ({
      key: crypto.randomUUID(), picture: await fetchPicture(shot, "shot"), caption: shot.caption ?? "", error: null,
    }))),
  ]);
}
