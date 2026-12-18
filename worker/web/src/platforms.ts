// The hubs in the header. This site is the PS Vita hub, at the root; the 3DS hub is a website of its own.
export interface Platform {
  id: string;
  title: string;
  url: string;
  api: string | null; // null: not open yet, the link is shown as "скоро"
}

export const PLATFORMS: readonly Platform[] = [
  { id: "vita", title: "PS Vita UA HUB", url: "/", api: "/v1" },
  { id: "3ds", title: "3DS UA HUB", url: "https://3ds-ua-hub.bolgar-maxym.workers.dev", api: "/v1" },
];
