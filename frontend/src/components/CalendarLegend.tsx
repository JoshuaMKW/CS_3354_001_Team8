// The one calendar legend. Swatches reuse the classes the blocks are drawn with.
import { legendItems } from '../lib/classTimes';

export function CalendarLegend({ selected = false, personal = true }: { selected?: boolean; personal?: boolean }) {
  return (
    <div className="legend">
      {legendItems({ selected, personal }).map((item) => (
        <span key={item.label}>
          <i className={item.swatch} />
          {item.label}
        </span>
      ))}
    </div>
  );
}
