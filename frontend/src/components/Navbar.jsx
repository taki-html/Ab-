import { useState } from 'react';
import { Link, useLocation } from 'react-router-dom';
import { BookOpen, Hexagon as HexIcon, Home, LayoutDashboard, Menu, X } from 'lucide-react';

const LINKS = [
  { to: '/', label: 'Início', icon: Home },
  { to: '/dashboard', label: 'Dashboard', icon: LayoutDashboard },
  { to: '/guia', label: 'Guia', icon: BookOpen },
];

export default function Navbar() {
  const location = useLocation();
  const [isOpen, setIsOpen] = useState(false);

  // /dashboard/eventos também acende o Dashboard
  const active = (path) => (path === '/' ? location.pathname === '/' : location.pathname.startsWith(path));
  const linkColor = (path) => (active(path) ? 'text-hive-yellow' : 'text-hive-text');

  return (
    <nav className="bg-hive-brown border-b-2 border-hive-gold sticky top-0 z-50 shadow-lg">
      <div className="px-4 md:px-8 py-4 flex justify-between items-center w-full">
        <Link to="/" className="text-2xl font-bold text-hive-yellow tracking-widest uppercase flex items-center gap-2">
          <HexIcon className="text-hive-gold" size={28} />
          The Hive
        </Link>

        <div className="hidden md:flex gap-8 font-medium">
          {LINKS.map((link) => (
            <Link key={link.to} to={link.to} className={`flex items-center gap-2 transition-colors hover:text-hive-yellow ${linkColor(link.to)}`}>
              <link.icon size={18} /> {link.label}
            </Link>
          ))}
        </div>

        <button
          onClick={() => setIsOpen(!isOpen)}
          aria-label={isOpen ? 'Fechar menu' : 'Abrir menu'}
          className="md:hidden text-hive-yellow hover:text-hive-gold transition-colors p-1"
        >
          {isOpen ? <X size={32} /> : <Menu size={32} />}
        </button>
      </div>

      {isOpen && (
        <div className="md:hidden bg-hive-black/95 border-t border-hive-gold/20 flex flex-col px-6 py-6 gap-6 shadow-2xl absolute w-full left-0">
          {LINKS.map((link) => (
            <Link key={link.to} to={link.to} onClick={() => setIsOpen(false)} className={`flex items-center gap-3 text-lg ${linkColor(link.to)}`}>
              <link.icon size={22} /> {link.label}
            </Link>
          ))}
        </div>
      )}
    </nav>
  );
}
