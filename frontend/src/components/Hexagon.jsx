export default function Hexagon({
  children,
  className = '',
  borderClassName = 'bg-hive-yellow/20',
  innerClassName = 'bg-hive-black',
}) {
  return (
    <div className={`relative group shrink-0 ${className}`}>
      {/* Camada de fora: recortada em hexágono, a cor dela vira a borda */}
      <div className={`absolute inset-0 clip-hexagon transition-all duration-300 ${borderClassName}`} />

      {/* Camada de dentro: 2px menor, deixa a borda aparecer */}
      <div className={`absolute inset-[2px] clip-hexagon flex flex-col justify-center items-center text-center transition-all duration-300 ${innerClassName}`}>
        <div className="relative z-10 w-full h-full">
          {children}
        </div>
      </div>
    </div>
  );
}
