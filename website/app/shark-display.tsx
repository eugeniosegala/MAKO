import { useEffect, useRef, useState, type CSSProperties, type ReactNode } from 'react';
import { animateWater, stillOcean } from './ascii-ocean';

const columnsPerTile = 12;
const maxTilesAcross = 8;

// Use distinct periods and stagger both the starting phase and vertical repeat distance.
const codeColumns = Array.from({ length: columnsPerTile * maxTilesAcross }, (_, column) => {
  const period = 1.2 + (column * 53 % 97) / 100;
  const phase = ((column * 71 + 17) % 101) / 101;
  const spacing = .82 + ((column * 67 + 19) % 97) / 200;
  return {
    '--scan-period': `${period}s`,
    '--scan-delay': `${-period * phase}s`,
    '--scan-phase': phase,
    '--scan-spacing': spacing,
  } as CSSProperties;
});

function SharkPiece({ className, columnCount }: { className: 'shark-tail' | 'shark-body'; columnCount: number }) {
  const imageRef = useRef<HTMLImageElement>(null);
  const [status, setStatus] = useState<'loading' | 'ready' | 'failed'>('loading');

  useEffect(() => {
    const image = imageRef.current;
    if (!image) return;
    let active = true;
    // Paint the glyphs and their backing once the artwork can cover them.
    image.decode().then(
      () => { if (active) setStatus('ready'); },
      () => { if (active) setStatus('failed'); },
    );
    return () => { active = false; };
  }, []);

  return (
    <div className={className}>
      {status === 'ready' && <span className="shark-backing" />}
      <img ref={imageRef} src="assets/mako-shark.webp" width={1280} height={640} alt="" fetchPriority="high" hidden={status === 'failed'} />
      {status === 'ready' && (
        <span className="shark-rain">
          {codeColumns.slice(0, columnCount).map((style, column) => <span key={column} style={style} />)}
        </span>
      )}
    </div>
  );
}

export function SharkHero({ children }: { children: ReactNode }) {
  const heroRef = useRef<HTMLElement>(null);
  const sharkArtRef = useRef<HTMLDivElement>(null);
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const water = useRef<ReturnType<typeof animateWater>>(undefined);
  const [visible, setVisible] = useState<boolean | null>(null);
  const [paused, setPaused] = useState(false);
  const [artWidth, setArtWidth] = useState(0);

  useEffect(() => {
    const hero = heroRef.current;
    const canvas = canvasRef.current;
    if (!hero || !canvas) return;
    let inView = false;
    const update = () => setVisible(inView && !document.hidden);
    const observer = new IntersectionObserver(([entry]) => {
      inView = entry.isIntersecting;
      update();
    });
    observer.observe(hero);
    document.addEventListener('visibilitychange', update);
    water.current = animateWater(hero, canvas);
    return () => {
      water.current?.dispose();
      water.current = undefined;
      observer.disconnect();
      document.removeEventListener('visibilitychange', update);
    };
  }, []);

  useEffect(() => {
    const art = sharkArtRef.current;
    if (!art) return;
    const observer = new ResizeObserver(([entry]) => setArtWidth(entry.contentRect.width));
    observer.observe(art);
    return () => observer.disconnect();
  }, []);

  const tileWidth = Math.max(116, artWidth / maxTilesAcross);
  const columnCount = Math.min(codeColumns.length, Math.ceil(artWidth / tileWidth * columnsPerTile));
  const running = visible === true && !paused;
  useEffect(() => { water.current?.setRunning(running); }, [running]);

  return (
    <section className="hero" ref={heroRef} data-running={running}>
      <div className="ascii-water" aria-hidden="true">
        <canvas ref={canvasRef} hidden />
        <pre>{stillOcean.map(({ text, accent }, row) => (
          <span key={row} style={accent ? { color: `var(${accent})` } : undefined}>{text}{row < stillOcean.length - 1 && '\n'}</span>
        ))}</pre>
      </div>
      <figure className="shark-display">
        <div className="shark-field" aria-hidden="true">
          <div ref={sharkArtRef} className="shark-art" style={{ '--glyph-tile': `${tileWidth}px` } as CSSProperties}>
            <SharkPiece className="shark-tail" columnCount={columnCount} />
            <SharkPiece className="shark-body" columnCount={columnCount} />
          </div>
        </div>
        <figcaption>
          <span className="sr-only">The MAKO shark swimming through waves drawn with ASCII characters.</span>
          {visible !== null && (
            <button type="button" onClick={() => setPaused(!paused)}>
              <span aria-hidden="true">{paused ? '▶' : 'Ⅱ'}</span> {paused ? 'Play' : 'Pause'} motion
            </button>
          )}
        </figcaption>
      </figure>
      {children}
    </section>
  );
}
