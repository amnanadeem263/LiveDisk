// Top view of the platter. Cylinder 0 is the outer edge; higher numbers are nearer the centre.
const C = 140;

export default function DiskView({ title, color, disk, head, tracks, note, jump, speed = 0 }) {
  const radius = (cyl) => 125 - (cyl / (disk - 1)) * 95;

  return (
    <figure className="disk">
      <figcaption style={{ color }}><b>{title}</b></figcaption>
      <svg viewBox="0 0 320 280" role="img" aria-label={`${title} head at cylinder ${Math.round(head)}`}>
        <circle cx={C} cy={C} r="132" fill="#e5e7eb" />
        {tracks.map((t) => (
          <circle key={t.cylinder} cx={C} cy={C} r={radius(t.cylinder)} fill="none"
            stroke={t.served ? color : "#4b5563"} strokeWidth={t.served ? 2 : 1}
            strokeDasharray={t.served ? undefined : "4 4"} />
        ))}
        <circle cx={C} cy={C} r="18" fill="#6b7280" />
        <g style={{ transform: `translateX(${radius(head)}px)`, transition: speed ? `transform ${speed}ms ease-in-out` : "none" }}>
          <line x1={C} y1={C} x2={C + 180} y2={C} stroke="#374151" strokeWidth="6" strokeLinecap="round" />
          <circle cx={C} cy={C} r="9" fill={color} stroke="#fff" strokeWidth="2" />
        </g>
      </svg>
      <p>Head at <b>{Math.round(head)}</b> {note}{jump && <span className="jump"> return jump</span>}</p>
    </figure>
  );
}
