## Launcher rehearsals

`launcher --tests` selects **R48 · Alpha 4**. First compare a nearby object with the background while turning your head. Then follow the 13 Alpha 4 immersion checks and the 14 continuity checks. The desktop shows the first sentence of each step. Expand it to read the rest. The headset has the full instruction. Restore your reload settings after the weapon checks.

Prior reviews remain available under **Session → Headset rehearsal**, each with its own marks. R48 also keeps its marks separate from the original immersion and continuity lists. The scene and half-rate setting still follow local preferences. Play as usual and review only what came up. No step gates play. All rehearsals use the same mod and controls.

Edit one JSON file per front. Keep the same ordered IDs in English and Brazilian Portuguese. Checklist titles and steps allow up to 200 UTF-8 bytes and IDs allow up to 64. Give each step an observable result. List existing scene IDs in `scenes`. Omit marks from source files.

Use `tools.json` for the equipment wheel, ladders and anchors. `construction.json` covers the PCC, project selection and materials. The delivery checklist connects these steps to travel and terminals. Ready means the steps can be followed in a headset. Mark each observed result separately.

A marked bilingual checklist lives at `<lab_dir>/launcher-rehearsals/<plan>/<revision>/checklist.json`. Its `title_pt_br` and `text_pt_br` fields translate the same items. Changing the language in VR updates the loaded sheet without losing marks. Raise the revision when changing a checklist that was already loaded. Older revisions retain their marks. On first use, existing language-specific files contribute their non-empty marks by ID. For conflicting marks the more recently modified sheet takes precedence, and both original files remain intact.

Choose the first rehearsal in the launcher before confirming the headset opening. Inside VR, open **This Run → Rehearsals** to select any ready plan or return to the default checklist. **Load in VR** lets the launcher make a selection during an active session. Pending plans stay in the launcher preview until their steps are ready. An upgraded session can load the catalog once using **Load in VR**.
