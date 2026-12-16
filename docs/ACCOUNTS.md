# Social accounts and profile kit

Plan for the official RevoCoin (RVC) accounts. **No account has been created yet.**
X and Reddit require a user-owned email or phone plus a verification code; this
machine cannot receive those codes, and fabricated emails or CAPTCHA bypasses are
not used. Bitcoin Talk requires a working email and two CAPTCHAs solved by a
person.

The handle checks below were run on 2026-12-16. Re-check at signup; names can be
taken at any time.

## Handles

| Platform | Preferred handle | Backup handles | Status on 2026-12-16 | Signup requirement |
| --- | --- | --- | --- | --- |
| X | `@RevoCoinRVC` | `@RevoCoinProject`, `@RVC_Coin` | Free. `@RevoCoin` is taken (dormant since July 2014). | Email or phone + code; new accounts may be asked for a phone. |
| Reddit | `u/RevoCoinRVC` | `u/RevoCoin_RVC` | Free. `u/RevoCoin` exists. | Phone, Apple, or email + verification. |
| Bitcoin Talk | `RevoCoinRVC` | `RevoCoin_RVC` | No profile found for `RevoCoinRVC`. | Working email (recommended), visual CAPTCHA, reCAPTCHA. |
| Reddit subreddit | `r/RevoCoin` | `r/RevoCoinRVC` | Existence not confirmed; Reddit blocks automated lookups. Try `r/RevoCoin` at creation. | Requires a Reddit account; new accounts may be rate-limited. |

Rules for the handles:

- Use the same handle everywhere so people can verify the account is the project.
- Put the website and repository in every profile that allows links.
- Never buy followers, engagement, volume, or promotion.
- Never mass-DM, DM first, or ask anyone for a seed phrase.
- Do not run signup or posting bots. Automation that violates a platform's terms
  puts the official handle at risk.

## Profile assets

Rendered from the existing RevoCoin logo; no new artwork or stock assets.

| File | Size | Use |
| --- | --- | --- |
| `site/social/avatar-400.png` | 400x400 | X avatar, Reddit avatar, Bitcoin Talk avatar |
| `site/social/banner-1500x500.png` | 1500x500 | X header, Reddit profile banner |

## Profile copy

### X

- **Display name:** `RevoCoin (RVC)`
- **Avatar:** `site/social/avatar-400.png`
- **Header:** `site/social/banner-1500x500.png`
- **Bio (fits the 160-character limit):**

  ```text
  Independent proof-of-work currency. Fair launch: no premine, no founder allocation, no token sale. Experimental, unaudited, no listing or reliable price.
  ```

- **Website:** `https://coolblox.github.io/RevoCoin/`
- **Location:** leave blank or `Independent`

### Reddit

- **Username:** `u/RevoCoinRVC`
- **Display name:** `RevoCoin (RVC)`
- **Avatar:** `site/social/avatar-400.png`
- **Banner:** `site/social/banner-1500x500.png`
- **About:**

  ```text
  Maintainer-run account for RevoCoin (RVC), an independent SHA-256d proof-of-work currency with its own genesis, addresses, ports, and files. No premine, no founder allocation, no token sale. Experimental, unaudited software with no exchange listing and no reliable price. The relay and explorer run on maintainer hardware and can be offline.
  ```

- **Subreddit (only if free):** `r/RevoCoin`, else `r/RevoCoinRVC`. Use the same
  title and description as above. Use it for release notes and weekly updates
  from `docs/ANNOUNCE.md`, not for price talk. If Reddit blocks creation from a
  new account, wait for the account to age instead of working around the limit.

### Bitcoin Talk

- **Username:** `RevoCoinRVC`
- **Avatar:** `site/social/avatar-400.png`
- **Personal text:** `Maintainer of RevoCoin (RVC)`
- **Website:** `https://coolblox.github.io/RevoCoin/`
- **Signature:** `RevoCoin (RVC): independent SHA-256d PoW, no premine. Experimental, unaudited, no listing, no reliable price.` (if the forum has unlocked signatures for the account)
- **First post:** the Bitcoin Talk draft in `docs/ANNOUNCE.md`, as a new topic
  in **Announcements (Altcoins)**. Refresh the height and supply from
  `https://desktop-b5l3vi2.tail1fad98.ts.net/status` before posting.

New Bitcoin Talk accounts are often rate-limited or restricted at first. Follow
the forum's prompts and rules; do not pad posts to raise activity.

## First posts

Post in this order so the project account has a home to link to:

1. **Bitcoin Talk thread** — post the `docs/ANNOUNCE.md` draft in Announcements
   (Altcoins) once the account can post.
2. **X thread** — post the six-post `docs/ANNOUNCE.md` X thread, or this single
   launch post with the site link:

   ```text
   RevoCoin (RVC) is live: an independent proof-of-work currency with no premine, its own genesis, and a public relay. It does not connect to Bitcoin.

   Experimental, unaudited, no exchange listing, no reliable price.

   https://coolblox.github.io/RevoCoin/?relay=https://desktop-b5l3vi2.tail1fad98.ts.net
   ```

3. **Reddit** — use the Reddit draft in `docs/ANNOUNCE.md`. Post it in the
   project subreddit first. Do not cross-post the same text to many communities
   on the same day, and only post in communities whose rules allow project
   announcements.

Every post must include the honest status line: no listing, no reliable price,
unaudited software, easy proof-of-work, experimental currency and not an
investment. Disclose that you are the maintainer.

## Security setup

Do these before posting anything:

- Use a **user-owned email** that will stay under the user's control. Do not use
  a disposable mailbox; losing the email loses the accounts.
- Use a unique password for each account, stored in a password manager. Do not
  put passwords, codes, or backup codes in this repository.
- Enable two-factor authentication where offered, preferably with an
  authenticator app. Save backup codes offline.
- Add every account as a recovery method for the project email, and keep a
  written recovery plan. The project email is the single point of failure.
- Never post wallet seed phrases, private keys, or wallet files anywhere. Social
  accounts do not need them.
- Use the same operating account (the signed-in Windows user) so the browser
  session and password manager stay consistent.

## What the maintainer must do (handoff)

The parts that cannot be automated are small:

1. Provide a **real email address** the user controls. X may also require a
   phone number; Reddit may offer phone, Apple, or email. Use the user's own.
2. At signup, enter the **verification code** sent to that email or phone.
3. Solve the **CAPTCHA** prompts, especially the two on Bitcoin Talk.
4. Save the account password and backup codes in the password manager.

After that, the assistant can fill in profiles, upload the avatar and banner,
and prepare or post the drafts from `docs/ANNOUNCE.md`.

## Status checklist

- [ ] User email chosen (and phone available if X or Reddit asks)
- [ ] X `@RevoCoinRVC` created, verified, 2FA on, profile complete
- [ ] Reddit `u/RevoCoinRVC` created, verified, 2FA on, profile complete
- [ ] Bitcoin Talk `RevoCoinRVC` created, profile complete, thread posted
- [ ] Subreddit created if available
- [ ] X launch thread posted with live relay and explorer links
- [ ] Reddit launch post made in a venue that allows it
- [ ] Height and supply refreshed immediately before each post
- [ ] Backup codes saved offline and not committed
